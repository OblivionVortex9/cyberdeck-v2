#include "OverviewRowsModel.h"
#include "SensorModel.h"

#include <QAbstractItemModelTester>
#include <QGuiApplication>
#include <QPersistentModelIndex>
#include <QSignalSpy>
#include <QRegularExpression>
#include <QTest>

namespace {
struct Entry {
    QString key, kind, group;
    int priority = 0;
    bool available = true;
    QString value = QStringLiteral("42");
};

class Source final : public QAbstractListModel
{
public:
    enum Role { Key = Qt::UserRole + 1, Kind, Group, Priority, Available, Value, PreviewName, Detail };
    QVector<Entry> rows;
    mutable int reads = 0;
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : rows.size(); }
    QVariant data(const QModelIndex &index, int role) const override {
        ++reads;
        if (!index.isValid() || index.model() != this || index.row() < 0 || index.row() >= rows.size()) return {};
        const auto &r = rows[index.row()];
        switch (role) {
        case Key: return r.key; case Kind: return r.kind; case Group: return r.group; case Priority: return r.priority;
        case Available: return r.available; case Value: return r.value; case PreviewName: return r.key;
        case Detail: return QStringLiteral("Details for ") + r.key; default: return {};
        }
    }
    QHash<int, QByteArray> roleNames() const override {
        return {{Key,"itemKey"},{Kind,"kind"},{Group,"summaryGroup"},{Priority,"summaryPriority"},
                {Available,"available"},{Value,"valueText"},{PreviewName,"previewName"},{Detail,"detail"}};
    }
    void replace(QVector<Entry> entries) { beginResetModel(); rows = std::move(entries); endResetModel(); }
    void append(const Entry &entry) { const int i = rows.size(); beginInsertRows({}, i, i); rows.append(entry); endInsertRows(); }
    void remove(int i) { beginRemoveRows({}, i, i); rows.removeAt(i); endRemoveRows(); }
    void move(int from, int to) {
        beginMoveRows({}, from, from, {}, to > from ? to + 1 : to); rows.move(from, to); endMoveRows();
    }
    void setAvailable(int i, bool available) { rows[i].available = available; emit dataChanged(index(i), index(i), {Available}); }
    void setValue(int i, const QString &value, bool allRoles = false) {
        rows[i].value = value; emit dataChanged(index(i), index(i), allRoles ? QList<int>() : QList<int>{Value});
    }
};

QStringList keys(const OverviewRowsModel &model, int role = Source::Key)
{
    QStringList result;
    for (int i = 0; i < model.rowCount(); ++i) result.append(model.data(model.index(i), role).toString());
    return result;
}

RawSensorReading sensor(const QString &key, const QString &driver, const QString &label, const QString &kind = QStringLiteral("temperature"))
{
    RawSensorReading result;
    result.itemKey = key; result.driver = driver; result.label = label; result.kind = kind;
    result.available = true; result.rawValue = kind == QStringLiteral("fan") ? 2400 : 42000;
    return result;
}
}

class OverviewTest final : public QObject
{
    Q_OBJECT
private slots:
    void init() { QTest::failOnWarning(QRegularExpression(QStringLiteral(".*"))); }

    void firstRowsCapsWithoutResetAndForwardsOriginalRoles()
    {
        Source source;
        source.replace({{"a"},{"b"},{"c"}});
        OverviewRowsModel preview(&source, 2);
        QAbstractItemModelTester tester(&preview, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QSignalSpy resets(&preview, &QAbstractItemModel::modelReset);
        int changes = 0;
        connect(&preview, &QAbstractItemModel::dataChanged, &preview, [&changes] { ++changes; });
        QCOMPARE(preview.roleNames(), source.roleNames());
        QCOMPARE(preview.count(), 2); QCOMPARE(preview.totalCount(), 3);
        QCOMPARE(keys(preview), QStringList({"a","b"}));
        const QPersistentModelIndex retained = preview.index(1);
        source.setValue(1, "88");
        QCOMPARE(preview.data(retained, Source::Value).toString(), QStringLiteral("88"));
        QVERIFY(changes > 0);
        QCOMPARE(preview.data(retained, Source::Detail).toString(), QStringLiteral("Details for b"));
        source.move(1, 0);
        QCOMPARE(keys(preview), QStringList({"b","a"}));
        QVERIFY(retained.isValid()); QCOMPARE(retained.row(), 0);
        source.remove(1);
        QCOMPARE(keys(preview), QStringList({"b","c"}));
        QCOMPARE(preview.totalCount(), 2);
        source.replace({{"b"},{"d"},{"e"}});
        QCOMPARE(keys(preview), QStringList({"b","d"}));
        QCOMPARE(preview.data(retained, Source::Key).toString(), QStringLiteral("b"));
        QCOMPARE(resets.count(), 0);
        QVERIFY(!preview.data(source.index(0), Source::Key).isValid());
        QCOMPARE(preview.rowCount(preview.index(0)), 0);
    }

    void gpuPrioritizesAvailableAndHasTwoAdapterCap()
    {
        Source source;
        source.replace({{"missing",{}, {}, 0, false},{"gpu1"},{"gpu2"},{"gpu3"}});
        OverviewRowsModel preview(&source, 20, OverviewRowsModel::Gpu);
        QAbstractItemModelTester tester(&preview, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QCOMPARE(keys(preview), QStringList({"gpu1","gpu2"}));
        const QPersistentModelIndex retained = preview.index(1);
        source.setAvailable(1, false);
        QTRY_COMPARE(keys(preview), QStringList({"gpu2","gpu3"}));
        QVERIFY(retained.isValid()); QCOMPARE(retained.row(), 0);
        source.setAvailable(2, false); source.setAvailable(3, false);
        QTRY_COMPARE(keys(preview), QStringList({"missing","gpu1"}));
        QCOMPARE(preview.totalCount(), 4);
    }

    void sensorsChooseDiverseComponentsAndPreferredChannels()
    {
        Source source;
        source.replace({{"core","temperature","processor",10}, {"control","temperature","processor",1},
                        {"die","temperature","processor",0}, {"hotspot","temperature","graphics",1},
                        {"edge","temperature","graphics",0}, {"firmware","temperature","firmware"},
                        {"wifi","temperature","network"}, {"disk","temperature","storage"},
                        {"fan3","fan","fan"}, {"fan1","fan","fan"}, {"fan2","fan","fan"}});
        OverviewRowsModel preview(&source, 50, OverviewRowsModel::Sensors);
        QAbstractItemModelTester tester(&preview, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QSignalSpy resets(&preview, &QAbstractItemModel::modelReset);
        QCOMPARE(keys(preview), QStringList({"die","edge","wifi","fan1","fan2"}));
        QCOMPARE(preview.count(), 5); QCOMPARE(preview.totalCount(), 11);
        const QPersistentModelIndex edge = preview.index(1);
        source.setAvailable(2, false); source.setAvailable(6, false);
        QTRY_COMPARE(keys(preview), QStringList({"control","edge","firmware","fan1","fan2"}));
        QVERIFY(edge.isValid()); QCOMPARE(edge.row(), 1);
        source.setAvailable(9, false);
        QTRY_COMPARE(keys(preview), QStringList({"control","edge","firmware","fan2","fan3"}));
        QCOMPARE(resets.count(), 0);
    }

    void shortagesAndUnavailableReadingsRemainHonest()
    {
        Source source;
        source.replace({{"badCpu","temperature","processor",0,false}, {"disk","temperature","storage"},
                        {"fan","fan","fan",0,false}, {"notSensor","voltage","device"}});
        OverviewRowsModel preview(&source, 5, OverviewRowsModel::Sensors);
        QCOMPARE(keys(preview), QStringList({"badCpu","disk","fan"}));
        QVERIFY(!preview.data(preview.index(0), Source::Available).toBool());
        QCOMPARE(preview.totalCount(), 4);
        OverviewRowsModel empty(&source, -1, OverviewRowsModel::Sensors);
        QCOMPARE(empty.count(), 0); QCOMPARE(empty.totalCount(), 4);
        OverviewRowsModel noSource(nullptr, 5);
        QCOMPARE(noSource.count(), 0); QCOMPARE(noSource.totalCount(), 0);
    }

    void snapshotUpdatesCoalesceSelectionWorkAndPreserveDelegateIdentity()
    {
        Source source;
        QVector<Entry> readings;
        for (int i = 0; i < 256; ++i) readings.append({QStringLiteral("cpu%1").arg(i,3,10,QLatin1Char('0')), "temperature", "processor", i});
        source.replace(readings);
        OverviewRowsModel preview(&source, 5, OverviewRowsModel::Sensors);
        QSignalSpy resets(&preview, &QAbstractItemModel::modelReset);
        QSignalSpy inserted(&preview, &QAbstractItemModel::rowsInserted);
        QSignalSpy removed(&preview, &QAbstractItemModel::rowsRemoved);
        const QPersistentModelIndex retained = preview.index(0);
        source.reads = 0;
        for (int i = 0; i < source.rows.size(); ++i) source.setValue(i, QString::number(i + 1), true);
        QCoreApplication::processEvents();
        QVERIFY2(source.reads < 256 * 20, "Selection must run once per snapshot, not once per source value");
        QCOMPARE(preview.data(retained, Source::Value).toString(), QStringLiteral("1"));
        QCOMPARE(inserted.count(), 0); QCOMPARE(removed.count(), 0); QCOMPARE(resets.count(), 0);
        QCOMPARE(retained.row(), 0); QCOMPARE(preview.count(), 3);
    }

    void sensorMetadataIsFriendlyAndIndependentOfTechnicalDisplayLabels()
    {
        SensorModel source;
        SensorSnapshot snapshot;
        snapshot.sequence = 1; snapshot.collectedAtUtc = QDateTime::currentDateTimeUtc();
        snapshot.readings = {sensor("cpuCore","coretemp","Core 0"), sensor("cpuPackage","coretemp","Package id 0"),
                             sensor("gpuHot","amdgpu","junction"), sensor("gpuEdge","amdgpu","edge"),
                             sensor("wifi","iwlwifi_1","temp1"), sensor("fw","acpitz","temp1"),
                             sensor("fan","thinkpad","fan1","fan")};
        source.applySnapshot(snapshot);
        OverviewRowsModel preview(&source, 5, OverviewRowsModel::Sensors);
        QCOMPARE(keys(preview, SensorModel::ItemKeyRole), QStringList({"cpuPackage","gpuEdge","wifi","fan"}));
        QCOMPARE(preview.data(preview.index(0), SensorModel::PreviewNameRole).toString(), QStringLiteral("Processor Temp."));
        QCOMPARE(preview.data(preview.index(1), SensorModel::PreviewNameRole).toString(), QStringLiteral("Graphics Temp."));
        QCOMPARE(preview.data(preview.index(2), SensorModel::PreviewNameRole).toString(), QStringLiteral("Wi-Fi Adapter Temp."));
        QCOMPARE(preview.data(preview.index(3), SensorModel::PreviewNameRole).toString(), QStringLiteral("Cooling Fan"));
        QVERIFY(source.data(source.index(0), SensorModel::DisplayNameRole).toString().contains("coretemp"));
        QCOMPARE(source.rowCount(), 7);
        const QPersistentModelIndex retained = preview.index(0);
        source.checkStale(snapshot.collectedAtUtc.addMSecs(SensorModel::staleAfterMs + 1));
        QCoreApplication::processEvents();
        QVERIFY(retained.isValid());
        QCOMPARE(preview.data(retained, SensorModel::ValueTextRole).toString(), QStringLiteral("Unavailable"));
        QCOMPARE(preview.data(retained, SensorModel::SummaryGroupRole).toString(), QStringLiteral("processor"));
        QCOMPARE(SensorModel::present(sensor("ctl","k10temp","Tctl")).previewName, QStringLiteral("Processor Temp."));
        QCOMPARE(SensorModel::present(sensor("fw","acpitz","temp1")).previewName, QStringLiteral("Firmware temperature"));
        QCOMPARE(SensorModel::present(sensor("unknown","unknown","temp1")).previewName, QStringLiteral("Device sensor"));
    }

    void sourceDestructionRemovesOnlyPreviewRows()
    {
        auto *source = new Source;
        source->replace({{"a"}});
        OverviewRowsModel preview(source, 1);
        QAbstractItemModelTester tester(&preview, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QSignalSpy resets(&preview, &QAbstractItemModel::modelReset);
        delete source;
        QCOMPARE(preview.count(), 0); QCOMPARE(preview.totalCount(), 0); QCOMPARE(resets.count(), 0);
    }
};

QTEST_MAIN(OverviewTest)
#include "overview.moc"
