#include "input.h"
#include "analysis.h"
#include <QRegularExpression>

namespace
{
QString clean(const QString& text)
{
    static const QRegularExpression hidden(R"([\p{C}\p{Zl}\p{Zp}])");
    check(!text.contains(hidden), "Удалите переносы строк и невидимые символы.");
    return text.trimmed();
}

QString title(const QString& text, int limit, const char* message)
{
    const QString value = clean(text).normalized(QString::NormalizationForm_C);
    static const QRegularExpression format(
        R"rx(\A[\p{L}\d№«"(][\p{L}\p{M}\d №.,:;!?/()+#&%_'"«»’–—-]*\z)rx");
    static const QRegularExpression letter(R"(\p{L})");
    check(value.size() <= limit && format.match(value).hasMatch() && value.contains(letter), message);
    return value;
}
}

namespace Input
{
QString fullName(const QString& text)
{
    const QString name = clean(text).simplified().normalized(QString::NormalizationForm_C);
    static const QRegularExpression word(R"(\A\p{L}[\p{L}\p{M}]*(?:[-'’]\p{L}[\p{L}\p{M}]*)*\z)");
    static const QRegularExpression initials(R"(\A\p{L}\.(?:\p{L}\.)?\z)");
    static const QRegularExpression latin(R"(\p{Latin})");
    static const QRegularExpression cyrillic(R"(\p{Cyrillic})");
    check(name.size() <= 120, "ФИО не должно превышать 120 символов.");
    const auto parts = name.split(' ');
    check(parts.size() >= 2, "В поле «ФИО» укажите фамилию и имя или инициалы. Отчество необязательно.");
    for (int i = 0; i < parts.size(); ++i)
    {
        const QString& part = parts.at(i);
        check((word.match(part).hasMatch() && part.size() >= 2) ||
                  (i > 0 && initials.match(part).hasMatch()),
              "Проверьте ФИО. Пример заполнения — Иванов Иван, Иванов И. И. или Анна-Мария Соколова.");
        check(!part.contains(latin) || !part.contains(cyrillic),
              "В одном слове ФИО смешаны кириллица и латиница.");
    }
    return name;
}

QString login(const QString& text)
{
    const QString value = clean(text);
    static const QRegularExpression format(R"(\A[A-Za-z](?:[._-]?[A-Za-z0-9])*\z)");
    check(value.size() >= 3 && value.size() <= 32 && format.match(value).hasMatch(),
          "Логин должен начинаться с латинской буквы. Длина от 3 до 32 знаков. "
          "Между буквами и цифрами допустимы одиночные точки, дефисы и подчёркивания.");
    return value.toLower();
}

QString studentCode(const QString& text)
{
    const QString value = clean(text);
    static const QRegularExpression format(R"(\A[A-Za-z0-9]+(?:[-_][A-Za-z0-9]+)*\z)");
    static const QRegularExpression digit("[0-9]");
    check(value.size() <= 32 && format.match(value).hasMatch() && value.contains(digit),
          "Номер зачётной книжки — до 32 знаков, хотя бы одна цифра. Допустимы латинские буквы, дефис и подчёркивание.");
    return value;
}

QString group(const QString& text)
{
    const QString value = clean(text).simplified();
    static const QRegularExpression format(R"(\A[\p{L}\d]+(?:[ /_.-][\p{L}\d]+)*\z)");
    check(value.size() <= 100 && format.match(value).hasMatch(),
          "Проверьте название группы. Пример — АБ-521. Максимум 100 символов.");
    return value;
}

QString subject(const QString& text)
{
    return title(text, 100, "Укажите название дисциплины до 100 символов, например «Криптография».");
}

QString workName(const QString& text)
{
    return title(text, 120, "Укажите название работы до 120 символов, например «Лабораторная № 1».");
}

QString topic(const QString& text)
{
    return title(text, 160, "Укажите тему занятия до 160 символов. В теме должны быть буквы.");
}

QString password(const QString& text)
{
    static const QRegularExpression invalid(R"([\p{Cc}\p{Cs}\p{Zl}\p{Zp}])");
    check(text.toUtf8().size() <= 72 && text.trimmed().toUcs4().size() >= 10 && !text.contains(invalid),
          "Укажите пароль от 10 символов без учёта крайних пробелов, до 72 байт в UTF-8.");
    return text;
}

const QStringList& workTypes()
{
    static const QStringList types{"Лабораторная", "Практическая", "Контрольная", "Тест",
                                   "Индивидуальная", "Курсовая", "Экзамен", "Другое"};
    return types;
}

const QStringList& lessonTypes()
{
    static const QStringList types{"Лекция", "Практика", "Лабораторная", "Консультация", "Другое"};
    return types;
}
}
