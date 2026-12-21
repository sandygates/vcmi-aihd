/*
 * HighResGuiLogTarget.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include "../../../lib/logging/CLogger.h"

#include <QObject>
#include <QString>
#include <QVector>

#include <atomic>
#include <mutex>

class HighResGuiLogTarget final : public QObject, public ILogTarget
{
	Q_OBJECT

public:
	struct Entry
	{
		int level = ELogLevel::INFO;
		QString message;
	};

	explicit HighResGuiLogTarget(QObject * parent = nullptr);

	void write(const LogRecord & record) override;
	QVector<Entry> takePending();

signals:
	void entriesAvailable();

private:
	mutable std::mutex pendingMutex;
	QVector<Entry> pendingEntries;
	std::atomic<bool> notified {false};
};
