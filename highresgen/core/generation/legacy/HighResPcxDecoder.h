/*
 * HighResPcxDecoder.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <QByteArray>
#include <QImage>
#include <QRgb>

#include <optional>

namespace HighResGenerationInternal
{
quint32 readUInt32LE(const uchar * data);
quint16 readUInt16LE(const uchar * data);
qint32 readInt32LE(const uchar * data);
bool hasBytes(const QByteArray & data, qint64 offset, qint64 count);
std::optional<int> h3PcxQuantizationBits(const QByteArray & data);
bool isH3Pcx(const QByteArray & data);
void writeH3PalettePixel(uchar * output, quint8 colorIndex, QRgb color);
QImage decodeH3Pcx(const QByteArray & data);
}
