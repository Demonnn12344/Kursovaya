#include "telemetry.h"

#include <locale.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_error(ReadStatus status, Position pos);
static void print_telemetry(const Telemetry *data);
static void print_q(const Report *report);
static void print_states(const Report *report);
static void print_incidents(const Report *report);
static void print_stats(const char *series, const Stats stats[]);
static int menu(void);
static int run(const char *path, int k, int interactive);

int main(int argc, char *argv[])
{
    const char *path = "telemetry.txt";
    int k = DEFAULT_K;

    setlocale(LC_CTYPE, ".UTF-8");
    setlocale(LC_NUMERIC, "C");
    if (argc > 3 || (argc == 3 && (strlen(argv[2]) != 1 ||
                                   argv[2][0] < '1' || argv[2][0] > '4'))) {
        fprintf(stderr, "Запуск: %s [файл [шаг от 1 до 4]]\n", argv[0]);
        return EXIT_FAILURE;
    }
    if (argc >= 2) {
        path = argv[1];
    }
    if (argc == 3) {
        k = argv[2][0] - '0';
    }
    puts("Контроль облачной инфраструктуры | Вариант 6");
    puts("Проверка телеметрии RPC, NIC и HDD на выход за диапазон.");
    return run(path, k, argc == 1);
}

/* Читаем один раз. При смене шага пересчитываем отчёт по тем же данным. */
static int run(const char *path, int k, int interactive)
{
    Telemetry *data;
    Report report;
    Position pos;
    ReadStatus status;
    char journal[1024];
    int length, result = EXIT_SUCCESS;

    length = snprintf(journal, sizeof journal, "%s.incidents.csv", path);
    if (length < 0 || (size_t)length >= sizeof journal) {
        fputs("Слишком длинный путь к журналу.\n", stderr);
        return EXIT_FAILURE;
    }
    data = malloc(sizeof *data);
    if (data == NULL) {
        fputs("Ошибка выделения памяти.\n", stderr);
        return EXIT_FAILURE;
    }
    printf("Входной файл: %s\n", path);
    status = read_telemetry(path, data, &pos);
    if (status != READ_OK) {
        print_error(status, pos);
        free(data);
        return EXIT_FAILURE;
    }
    print_telemetry(data);
    while (k != 0) {
        if (!analyze(data, k, &report)) {
            fputs("Недопустимый шаг сравнения.\n", stderr);
            result = EXIT_FAILURE;
            break;
        }
        printf("\nШаг k = %d | Границы Q: [%.1f, %.1f]\n", k, -LIMIT, LIMIT);
        print_q(&report);
        print_states(&report);
        print_incidents(&report);
        puts("\nРяд    Код    n    Среднее       Мин.        Макс.       Размах");
        print_stats("X", report.x_stats);
        print_stats("Q", report.q_stats);
        if (!save_incidents(journal, &report)) {
            fprintf(stderr, "Ошибка записи журнала %s.\n", journal);
            result = EXIT_FAILURE;
            break;
        }
        printf("Журнал: %s\n", journal);
        k = interactive ? menu() : 0;
    }
    free(data);
    return result;
}

/* Команда совпадает с новым шагом. Конец ввода завершает работу. */
static int menu(void)
{
    char input[64];
    int ch;

    for (;;) {
        puts("\n1-4 — пересчитать с выбранным шагом | 0 — выход");
        printf("Выбор: ");
        fflush(stdout);
        if (!fgets(input, sizeof input, stdin)) {
            return 0;
        }
        if (!strchr(input, '\n') && !feof(stdin)) {
            do {
                ch = getchar();
            } while (ch != '\n' && ch != EOF);
        } else if (input[0] >= '0' && input[0] <= '4' &&
                   input[1 + strspn(input + 1, " \t\r\n")] == '\0') {
            return input[0] - '0';
        }
        puts("Введите одно число от 0 до 4.");
    }
}

static void print_error(ReadStatus status, Position pos)
{
    switch (status) {
        case OPEN_ERROR: fputs("Не удалось открыть входной файл.\n", stderr); break;
        case IO_ERROR: fprintf(stderr, "Ошибка чтения после строки %zu.\n", pos.line); break;
        case CLOSE_ERROR: fputs("Ошибка закрытия файла.\n", stderr); break;
        case EMPTY_FILE: fputs("Файл не содержит измерений.\n", stderr); break;
        case BAD_LINE:
            fprintf(stderr, "Строка %zu слишком длинная или содержит нулевой байт.\n", pos.line);
            break;
        case BAD_RECORD:
        case UNKNOWN_CODE:
        case DUPLICATE:
            fprintf(stderr, "Строка %zu, запись %d. ", pos.line, pos.record);
            if (status == UNKNOWN_CODE) {
                fputs("Неизвестный компонент. Допустимы RPC, NIC, HDD.\n", stderr);
            } else if (status == DUPLICATE) {
                fputs("Повтор измерения для того же компонента и отсчёта.\n", stderr);
            } else {
                fputs("Ожидается код;отсчёт от 1 до 5;число.\n", stderr);
            }
            break;
        case READ_OK: break;
    }
}

static void print_telemetry(const Telemetry *data)
{
    int t, c;

    printf("Измерений: %d из %d. Пропусков: %d.\n", data->count,
           POINTS * COMPONENTS, POINTS * COMPONENTS - data->count);
    puts("\nX          RPC          NIC          HDD");
    for (t = 0; t < POINTS; ++t) {
        printf("%d", t + 1);
        for (c = 0; c < COMPONENTS; ++c) {
            if (data->seen[t][c]) {
                printf("%13.7g", data->x[t][c]);
            } else {
                printf("%13s", "-");
            }
        }
        putchar('\n');
    }
}

static void print_q(const Report *report)
{
    int t, c;

    puts("Q          RPC          NIC          HDD");
    for (t = 0; t < POINTS; ++t) {
        printf("%d", t + 1);
        for (c = 0; c < COMPONENTS; ++c) {
            if (isfinite(report->q[t][c])) {
                printf("%+13.6f", report->q[t][c]);
            } else {
                printf("%13s", "-");
            }
        }
        putchar('\n');
    }
}

static void print_states(const Report *report)
{
    const char *labels[] = {"НЕТ ДАННЫХ", "X <= 0", "НОРМА", "ТРЕВОГА"};
    int t;

    puts("\nСостояния | RPC | NIC | HDD");
    for (t = 0; t < POINTS; ++t) {
        printf("%d | %s | %s | %s\n", t + 1, labels[report->state[t][0]],
               labels[report->state[t][1]], labels[report->state[t][2]]);
    }
}

static void print_incidents(const Report *report)
{
    int i;
    const Incident *event;

    printf("\nИнцидентов: %d\n", report->count);
    for (i = 0; i < report->count; ++i) {
        event = &report->incidents[i];
        printf("Отсчёт %d | тип %d | Q = %+.6f\n",
               event->time, event->type, event->value);
    }
}

static void print_stats(const char *series, const Stats stats[])
{
    int c;

    for (c = 0; c < COMPONENTS; ++c) {
        printf("%s      %s    %d", series, names[c], stats[c].n);
        if (stats[c].n == 0) {
            puts("    нет данных");
        } else {
            int precision = series[0] == 'X' ? 2 : 6;
            printf("%12.*f%12.*f%12.*f%12.*f\n",
                   precision, stats[c].mean, precision, stats[c].min,
                   precision, stats[c].max, precision, stats[c].range);
        }
    }
}
