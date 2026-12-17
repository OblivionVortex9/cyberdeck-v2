#include "GpuProbe.h"
#include <QCoreApplication>
#include <QFile>
#include <cstdio>
int main(int argc,char *argv[])
{
    QCoreApplication app(argc,argv);
    if(argc!=2)return 2;
    const auto result=GpuProbe::collect(QString::fromLocal8Bit(argv[1]));
    const auto output=GpuProbe::encode(result);
    if(output.size()>GpuProbe::outputLimit)return 3;
    QFile standardOutput;if(!standardOutput.open(stdout,QIODevice::WriteOnly))return 4;
    return standardOutput.write(output)==output.size()&&standardOutput.flush()?0:4;
}
