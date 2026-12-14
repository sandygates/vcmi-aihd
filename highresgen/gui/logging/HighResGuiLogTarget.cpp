/*
 * HighResGuiLogTarget.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "HighResGuiLogTarget.h"

#include <vstd/DateUtils.h>

#include <chrono>
#include <iomanip>
#include <sstream>

HighResGuiLogTarget::HighResGuiLogTarget(QObject * parent)
	: QObject(parent)
{
}

void HighResGuiLogTarget::write(const LogRecord & record)
{
	const auto milliseconds =
		std::chrono::duration_cast<std::chrono::milliseconds>(
			record.timeStamp.time_since_epoch()
		) % 1000;
	const std::tm localTime = vstd::safeLocalTime(
		std::chrono::system_clock::to_time_t(record.timeStamp)
	);
	std::ostringstream message;
	message
		<< '['
		<< std::put_time(&localTime, "%H:%M:%S")
		<< '.'
		<< std::setfill('0')
		<< std::setw(3)
		<< milliseconds.count()
		<< "] "
		<< ELogLevel::to_string(record.level)
		<< ' '
		<< record.domain.getName()
		<< " ["
		<< record.threadId
		<< "] - "
		<< record.message;
	emit messageReady(record.level, QString::fromStdString(message.str()));
}
