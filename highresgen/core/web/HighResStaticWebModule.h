/*
 * HighResStaticWebModule.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include "HighResWebModule.h"

#include <QString>

class HighResStaticWebModule final : public HighResWebModule
{
public:
	HighResStaticWebModule(
		QString mountPoint,
		QString resourceRoot,
		QString defaultDocument
	);

	QVector<QString> mountPoints() const override;
	void handleRequest(
		const QString & mountPoint,
		const QString & path,
		const QString & query,
		const QByteArray & method,
		const QByteArray & body,
		HighResWebResponse & response
	) override;

private:
	QString mountPoint;
	QString resourceRoot;
	QString defaultDocument;
};
