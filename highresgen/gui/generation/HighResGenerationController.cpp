/*
 * HighResGenerationController.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "../StdInc.h"

#include "HighResGenerationController.h"
#include "WorkerProcessController.h"

#include "../common/HighResDialogHelpers.h"

#include <QCoreApplication>
#include <QMetaObject>
#include <QThread>

using namespace HighResUi;

HighResGenerationController::HighResGenerationController(QObject * parent)
	: QObject(parent)
	, thread(new QThread(this))
	, generator(new HighResModGenerator())
	, workerProcess(new WorkerProcessController(this))
{
	thread->setObjectName(QStringLiteral("HD generator UI helper"));
	// The generator owns the long-running pipeline and must be destroyed on its own thread.
	generator->moveToThread(thread);
	connect(thread, &QThread::finished, generator, &QObject::deleteLater);
	thread->start();
}

HighResGenerationController::~HighResGenerationController()
{
	// Dialog teardown normally calls shutdown explicitly; this covers direct destruction.
	if(thread->isRunning() && !shutdownRequested)
		shutdown(nullptr, true);
}

void HighResGenerationController::beginUiSession(const QString & logPath)
{
	QMetaObject::invokeMethod(
		generator,
		[generator = generator, logPath]()
		{
			generator->beginSession(logPath, {});
		},
		Qt::QueuedConnection
	);
}

void HighResGenerationController::shutdown(QObject * owner, bool requestGeneratorShutdown)
{
	if(shutdownRequested || !thread->isRunning())
		return;

	shutdownRequested = true;
	QObject::disconnect(generator, nullptr, owner, nullptr);
	if(requestGeneratorShutdown)
		generator->requestShutdown();

	// Generation may take time to drain after the dialog closes. Detach the thread
	// and keep QApplication alive until QThread::finished releases both objects.
	retainApplicationForBackgroundTask();
	thread->setParent(nullptr);
	QObject::connect(
		thread,
		&QThread::finished,
		thread,
		&QObject::deleteLater,
		Qt::QueuedConnection
	);
	QObject::connect(
		thread,
		&QThread::finished,
		qApp,
		[]() { releaseApplicationAfterBackgroundTask(); },
		Qt::QueuedConnection
	);
	QMetaObject::invokeMethod(
		generator,
		[generator = generator]()
		{
			QThread * currentThread = QThread::currentThread();
			// Do not quit the event loop while the generator still accesses its members.
			while(generator->isBusy())
				QThread::msleep(20);
			currentThread->quit();
		},
		Qt::QueuedConnection
	);
}
