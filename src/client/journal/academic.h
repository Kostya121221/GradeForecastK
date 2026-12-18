#pragma once

#include "client.h"
#include "course_rules.h"
#include "journal_widgets.h"
#include <functional>
#include <memory>
#include <vector>

struct Student
{
    QString name;
    QString code;
    QJsonObject record;
};

class Academic final : public QWidget
{
    Client& api;
    const bool teacher;
    QComboBox* selector = new QComboBox;
    QLabel* summary = Journal::label({});
    QTabWidget* pages = new QTabWidget;
    QTableWidget* journal = Journal::grid();
    QTableWidget* planTable = Journal::grid();
    QTableWidget* presence = Journal::grid();
    QTableWidget* analysis = Journal::grid();
    QTableWidget* students = Journal::grid();
    QTableWidget* works = Journal::grid();
    QTabWidget* reports = new QTabWidget;
    QLabel* scale = Journal::label({});
    QLineEdit* search = new QLineEdit;
    QCheckBox* riskOnly = new QCheckBox("Только группа риска");
    QPushButton* modelButton = nullptr;
    QDate asOf;
    QJsonObject course, plan;
    QJsonArray lessons;
    std::vector<Work> tasks;
    std::vector<Student> rows;
    int total = 0;

    bool attempt(const std::function<void()>& handler);
    QPushButton* action(QLayout* bar, const QString& title, std::function<void()> handler);
    QVBoxLayout* page(QString name);
    QJsonObject request(QJsonObject args = {});
    void updateData(QString operation, QJsonObject args);
    void refresh();
    void openCourse();
    void reload();
    bool exam() const;
    bool archived(const QJsonObject& row) const;
    bool editable(const QJsonObject& row) const;
    QString academicYear() const;
    QString forecastText(QJsonValue value) const;
    void ensureCurrent();
    QString grade(QJsonValue value) const;
    void fillPlan();
    void prepareColumns();
    void fillRows();
    bool canReachPass(const QJsonObject& row, int index) const;
    void fillWorks();
    const Student& studentAt(int row) const;
    QJsonObject selectedStudent(int row) const;
    void filter();
    void showEditor(QDialog& dialog, const std::function<void()>& save);
    void editPlan();
    void onScoreClicked(int row, int column);
    void onAttendanceClicked(int row, int column);
    void enterScore(int row, int column);
    void confirm();
    void addLesson();
    void mark(int index);
    void save(bool encrypted);
    void simulate();
    void riskFile(bool read);

  public:
    Academic(Client& client, bool editAllowed);
    std::unique_ptr<QDialog> createScenario();
    void prepareRiskTable(QTableWidget* table, bool read);
    void saveArchive(bool byWork, const QString& path, const QByteArray& password);
};

QWidget* academic(Client& api, const QString& role);
