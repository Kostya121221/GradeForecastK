#include "report_export.h"
#include <QtWidgets>
#include <memory>
#include <array>
#include <zip.h>

#include <QDir>
#include <QSaveFile>
#include <QFileInfo>
#include <QString>
#include <sys/stat.h>
#include <unistd.h>
#include <stdexcept>
#include <string>

QString exportDirectory()
{
    const QString id = qEnvironmentVariable("GF_PROFILE");
    if (id.size() == 16 && QByteArray::fromHex(id.toLatin1()).toHex().toUpper() == id.toLatin1())
    {
        return QDir::home().filePath(".local/share/GradeForecast/exports/" + id);
    }
    if (qEnvironmentVariableIsSet("GF_PRIVATE_EXPORTS"))
    {
        return QDir::home().filePath(".local/share/GradeForecast/exports");
    }
    if (QDir("/exports").exists())
    {
        return "/exports";
    }
    return QDir::current().filePath("exports");
}

QString checkedFile(const QString& path, const QString& extension)
{
    const QFileInfo target(path);
    const QFileInfo folder(exportDirectory());

    struct stat status
    {
    };

    const QByteArray name = QFile::encodeName(target.absoluteFilePath());
    if (target.exists() && (lstat(name.constData(), &status) != 0 || !S_ISREG(status.st_mode) ||
                            status.st_nlink != 1 || status.st_uid != geteuid()))
    {
        throw std::runtime_error("Выберите собственный файл без дополнительных ссылок.");
    }
    if (!folder.isDir() || folder.isSymLink() || target.isSymLink() ||
        target.dir().canonicalPath() != folder.canonicalFilePath() ||
        target.suffix().compare(extension, Qt::CaseInsensitive) != 0 || target.fileName().startsWith('.') ||
        (target.exists() && !target.isFile()))
    {
        throw std::runtime_error(QString("Выберите обычный файл .%1 в папке %2.")
                                     .arg(extension, folder.absoluteFilePath())
                                     .toStdString());
    }
    return QDir(folder.canonicalFilePath()).filePath(target.fileName());
}

void saveTsv(const QString& path, const std::string& contents)
{
    QSaveFile file(checkedFile(path, "tsv"));
    const auto size = static_cast<qint64>(contents.size());
    if (!file.open(QIODevice::WriteOnly) ||
        !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) ||
        file.write(contents.data(), size) != size || !file.commit())
    {
        throw std::runtime_error("Не удалось сохранить файл. Проверьте права доступа и свободное место.");
    }
}

QByteArray tsv(const QTableWidget* table)
{
    QByteArray data("\xef\xbb\xbf");
    for (int row = -1; row < table->rowCount(); ++row)
    {
        if (row >= 0 && table->isRowHidden(row))
        {
            continue;
        }
        for (int column = 0; column < table->columnCount(); ++column)
        {
            QTableWidgetItem* item = row < 0 ? table->horizontalHeaderItem(column) : table->item(row, column);
            QString text = item ? item->text().trimmed() : QString();
            text.replace('\t', ' ').replace('\r', ' ').replace('\n', ' ');
            if (!text.isEmpty() && QString("=+@-").contains(text.at(0)))
            {
                text.prepend('\'');
            }
            if (column)
            {
                data += '\t';
            }
            data += text.toUtf8();
        }
        data += '\n';
    }
    return data;
}

void writeEncrypted(QSaveFile& file, const char* entry, const std::string& contents, const char* password)
{
    using Source = std::unique_ptr<zip_source_t, decltype(&zip_source_free)>;
    using Archive = std::unique_ptr<zip_t, decltype(&zip_discard)>;
    Source memory(zip_source_buffer_create(nullptr, 0, 0, nullptr), zip_source_free);
    if (!memory)
    {
        throw std::runtime_error("Недостаточно памяти для архива.");
    }
    Archive archive(zip_open_from_source(memory.get(), ZIP_CREATE | ZIP_TRUNCATE, nullptr), zip_discard);
    if (!archive)
    {
        throw std::runtime_error("Не удалось создать ZIP.");
    }
    zip_source_keep(memory.get());
    Source table(zip_source_buffer(archive.get(), contents.data(), contents.size(), 0), zip_source_free);
    if (!table || zip_file_add(archive.get(), entry, table.get(), ZIP_FL_ENC_UTF_8) != 0)
    {
        throw std::runtime_error("Не удалось подготовить данные.");
    }
    table.release();
    if (zip_file_set_encryption(archive.get(), 0, ZIP_EM_AES_256, password) < 0 ||
        zip_close(archive.get()) != 0)
    {
        throw std::runtime_error("Не удалось зашифровать файл. Архив не сохранён.");
    }
    archive.release();
    if (zip_source_open(memory.get()) < 0)
    {
        throw std::runtime_error("Не удалось прочитать ZIP.");
    }
    std::array<char, 16384> buffer{};
    zip_int64_t size;
    while ((size = zip_source_read(memory.get(), buffer.data(), buffer.size())) > 0)
    {
        if (file.write(buffer.data(), size) != size)
        {
            break;
        }
    }
    if (zip_source_close(memory.get()) != 0 || size != 0)
    {
        throw std::runtime_error("Ошибка записи ZIP.");
    }
}

QByteArray askArchivePassword(QWidget* parent)
{
    QDialog dialog(parent);
    dialog.setWindowTitle("Пароль архива");
    QVBoxLayout* layout = new QVBoxLayout(&dialog);
    QLabel* hint = new QLabel(
        "Задайте отдельный пароль от 12 символов. Передайте его получателю другим способом. Восстановить пароль архива нельзя.");
    hint->setWordWrap(true);
    layout->addWidget(hint);
    QFormLayout* form = new QFormLayout;
    QLineEdit* first = new QLineEdit;
    QLineEdit* again = new QLineEdit;
    for (QLineEdit* field : {first, again})
    {
        field->setEchoMode(QLineEdit::Password);
        field->setMaxLength(128);
    }
    form->addRow("Пароль", first);
    form->addRow("Повторите пароль", again);
    layout->addLayout(form);
    QLabel* error = new QLabel;
    error->setProperty("tone", "warning");
    layout->addWidget(error);
    QDialogButtonBox* buttons = new QDialogButtonBox;
    QPushButton* accept = buttons->addButton("Создать ZIP", QDialogButtonBox::AcceptRole);
    accept->setDefault(true);
    buttons->addButton("Отмена", QDialogButtonBox::RejectRole);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&]
    {
        if (first->text().trimmed().size() < 12 || first->text().contains(QChar::Null))
        {
            error->setText("Укажите пароль длиной от 12 символов.");
        }
        else if (first->text() != again->text())
        {
            error->setText("Пароли не совпадают.");
        }
        else
        {
            dialog.accept();
        }
    });
    first->setFocus();
    dialog.resize(560, dialog.sizeHint().height());
    if (dialog.exec() != QDialog::Accepted)
    {
        return {};
    }
    return first->text().toUtf8();
}
