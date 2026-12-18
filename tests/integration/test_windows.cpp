#include "academic.h"
#include "report_export.h"

using namespace Journal;

QByteArray testReport(QWidget* widget, bool worksTab)
{
    QTableWidget* report = widget->findChild<QTableWidget*>(worksTab ? "worksReport" : "studentsReport");
    require(report && report->isEnabled(), "Отчёт ещё не загружен.");
    return tsv(report);
}

void previewScenario(QWidget* widget, const std::function<void(QDialog&)>& inspect)
{
    Academic* view = dynamic_cast<Academic*>(widget);
    require(view, "Журнал не найден.");
    std::unique_ptr<QDialog> dialog = view->createScenario();
    inspect(*dialog);
}

void previewRisk(QWidget* widget, bool read, const std::function<void(QTableWidget*)>& inspect)
{
    Academic* view = dynamic_cast<Academic*>(widget);
    require(view, "Журнал не найден.");
    QTableWidget table;
    view->prepareRiskTable(&table, read);
    inspect(&table);
}

void archiveReport(QWidget* widget, bool byWork, const QString& path, const QByteArray& password)
{
    Academic* view = dynamic_cast<Academic*>(widget);
    require(view, "Журнал не найден.");
    view->saveArchive(byWork, path, password);
}
