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

class HighResGuiLogTarget final : public QObject, public ILogTarget
{
	Q_OBJECT

public:
	explicit HighResGuiLogTarget(QObject * parent = nullptr);

	void write(const LogRecord & record) override;

signals:
	void messageReady(int level, const QString & message);
};
