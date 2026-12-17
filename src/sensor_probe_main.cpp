#include "SensorProbe.h"

#include <QCoreApplication>
#include <QFile>

#include <cstdio>

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    if (argc != 3) return 2;
    const auto inventory = SensorProbe::collect(QString::fromLocal8Bit(argv[1]), QString::fromLocal8Bit(argv[2]));
    const auto output = SensorProbe::encode(inventory);
    if (output.size() > SensorProbe::outputLimit) return 3;
    QFile standardOutput;
    if (!standardOutput.open(stdout, QIODevice::WriteOnly)) return 4;
    qint64 written = 0;
    while (written < output.size()) {
        const qint64 count = standardOutput.write(output.constData() + written, output.size() - written);
        if (count <= 0) return 4;
        written += count;
    }
    return standardOutput.flush() ? 0 : 4;
}
