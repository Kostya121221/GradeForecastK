#include "journal_widgets.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace Journal
{
void require(bool ok, const char* message)
{
    if (!ok)
    {
        throw std::runtime_error(message);
    }
}

QLabel* label(const QString& text)
{
    QLabel* textLabel = new QLabel;
    textLabel->setTextFormat(Qt::PlainText);
    textLabel->setText(text);
    textLabel->setWordWrap(true);
    return textLabel;
}

QSpinBox* number(int from, int to, int n)
{
    QSpinBox* box = new QSpinBox;
    box->setRange(from, to);
    box->setValue(n);
    return box;
}

QComboBox* choice(QStringList values, QString selected)
{
    QComboBox* box = new QComboBox;
    box->addItems(values);
    if (!selected.isEmpty())
    {
        box->setCurrentText(selected);
    }
    return box;
}

QTableWidget* grid()
{
    QTableWidget* table = new QTableWidget;
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setAlternatingRowColors(true);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->verticalHeader()->hide();
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setStretchLastSection(true);
    table->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    return table;
}

void head(QTableWidget* table, QStringList titles)
{
    table->setSortingEnabled(false);
    table->clear();
    table->setRowCount(0);
    table->setColumnCount(titles.size());
    table->setHorizontalHeaderLabels(titles);
}

class Cell : public QTableWidgetItem
{
  public:
    using QTableWidgetItem::QTableWidgetItem;

    bool operator<(const QTableWidgetItem& rhs) const override
    {
        bool a = false, b = false;
        double x = QString(text()).replace(',', '.').toDouble(&a);
        double y = QString(rhs.text()).replace(',', '.').toDouble(&b);
        if (a && b)
        {
            return x < y;
        }
        if (a != b)
        {
            return a;
        }
        return QString::localeAwareCompare(text(), rhs.text()) < 0;
    }
};

int appendRow(QTableWidget* table, const QStringList& values)
{
    int row = table->rowCount();
    table->insertRow(row);
    int column = 0;
    for (const QString& value : values)
    {
        Cell* item = new Cell(value);
        item->setToolTip(value);
        table->setItem(row, column++, item);
    }
    return row;
}

QString decimal(double n, double boundary)
{
    double limit = std::ceil(n);
    if (boundary > n)
    {
        limit = std::min(limit, boundary);
    }
    int digits = 1;
    double halfStep = 0.05;
    while (digits < 5 && ((limit > n && limit - n <= halfStep + 1e-12) || (n > 0 && n < halfStep)))
    {
        ++digits;
        halfStep /= 10;
    }
    return QString::number(n, 'f', digits).replace('.', ',');
}

QString printable(QJsonValue value)
{
    if (value.isDouble() && value.toDouble() != value.toInt())
    {
        return decimal(value.toDouble());
    }
    QString text = value.toVariant().toString();
    return text.isEmpty() ? QString("—") : text;
}

QString studentName(const QJsonObject& row)
{
    return row["name"].toString() + "  ·  " + row["code"].toString();
}

QString dateText(QString s)
{
    QDate d = QDate::fromString(s, Qt::ISODate);
    return d.isValid() ? d.toString("dd.MM.yyyy") : "—";
}

bool atRisk(const QJsonObject& row)
{
    return QStringList{"средний", "высокий", "критический"}.contains(row["risk"].toString());
}
}
