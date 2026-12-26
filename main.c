#include "telemetry.h"

#include <locale.h>
#include <stdio.h>
#include <stdlib.h>

static void print_read_error(ReadStatus status, const ReadDetails *details);
static const char *state_name(int state);
static void print_telemetry(float x[][COMP_COUNT]);
static void print_q(float q[][COMP_COUNT]);
static void print_states(int states[][COMP_COUNT]);
static void print_incidents(const Incident incidents[], int incident_count);

int main(int argc, char *argv[])
{
    const char *path = argc == 2 ? argv[1] : "telemetry.txt";
    Telemetry *data;
    ReadDetails details;
    ReadStatus status;
    float q[POINTS_COUNT][COMP_COUNT] = {{0.0f}};
    int states[POINTS_COUNT][COMP_COUNT];
    Incident incidents[POINTS_COUNT];
    int incident_count = 0;
    int t, c;

    setlocale(LC_ALL, ".UTF-8");
    setlocale(LC_NUMERIC, "C");

    if (argc > 2) {
        fprintf(stderr, "Использование: %s [файл_телеметрии]\n", argv[0]);
        return EXIT_FAILURE;
    }
    puts("Контроль облачной инфраструктуры (вариант 7, КТ3)");
    printf("Входной файл: %s\n", path);

    data = malloc(sizeof *data);
    if (data == NULL) {
        fputs("Ошибка: не удалось выделить память для телеметрии.\n", stderr);
        return EXIT_FAILURE;
    }
    status = read_telemetry(path, data, &details);
    if (status != READ_OK) {
        print_read_error(status, &details);
        free(data);
        return EXIT_FAILURE;
    }
    printf("Принято измерений: %zu. Пропущено неизвестных кодов: %zu.\n",
           data->accepted, data->skipped);

    for (t = 0; t < POINTS_COUNT; ++t) {
        for (c = 0; c < COMP_COUNT; ++c) {
            if (t >= K_PARAM) {
                q[t][c] = calc_q(data->x[t][c], data->x[t - K_PARAM][c], D_PARAM);
            }
            states[t][c] = ST_UNAVAILABLE;
            if (t > K_PARAM) {
                states[t][c] = check_state(q[t][c], q[t - 1][c], EPS);
            }
        }

        if (check_incident(states[t], COMP_COUNT)) {
            incidents[incident_count] = make_incident(t + 1, states[t], q[t]);
            ++incident_count;
        }
    }

    print_telemetry(data->x);
    print_q(q);
    print_states(states);
    print_incidents(incidents, incident_count);
    free(data);
    return EXIT_SUCCESS;
}

static const char *state_name(int state)
{
    switch (state) {
        case ST_GROWTH: return "РОСТ";
        case ST_DECLINE: return "СНИЖЕНИЕ";
        case ST_NORM: return "НОРМА";
        default: return "НЕТ ДАННЫХ";
    }
}

static void print_telemetry(float x[][COMP_COUNT])
{
    int t;

    puts("\nИсходная телеметрия (%)");
    puts("t | SSD | APP | LOG");
    for (t = 0; t < POINTS_COUNT; ++t) {
        printf("%d | %.7g | %.7g | %.7g\n", t + 1, x[t][0], x[t][1], x[t][2]);
    }
}

static void print_q(float q[][COMP_COUNT])
{
    int t;

    printf("\nНормированное изменение Q (k = %d, D = %.0f п. п.)\n",
           K_PARAM, D_PARAM);
    puts("t | SSD | APP | LOG");
    for (t = K_PARAM; t < POINTS_COUNT; ++t) {
        printf("%d | %+.3f | %+.3f | %+.3f\n", t + 1, q[t][0], q[t][1], q[t][2]);
    }
}

static void print_states(int states[][COMP_COUNT])
{
    int t;

    puts("\nСостояния компонентов");
    puts("t | SSD | APP | LOG");
    for (t = 0; t < POINTS_COUNT; ++t) {
        printf("%d | %s | %s | %s\n", t + 1, state_name(states[t][0]),
               state_name(states[t][1]), state_name(states[t][2]));
    }
}

static void print_incidents(const Incident incidents[], int incident_count)
{
    int i;

    puts("\nЖурнал инцидентов");
    if (incident_count == 0) {
        puts("Инцидентов не обнаружено.");
    }
    for (i = 0; i < incident_count; ++i) {
        printf("Отсчёт %d | тип %d | проблемных компонентов %d | Q = %+.3f\n",
               incidents[i].time, incidents[i].type,
               incidents[i].count, incidents[i].value);
    }
}

static void print_read_error(ReadStatus status, const ReadDetails *details)
{
    switch (status) {
        case READ_OPEN_ERROR:
            fputs("Ошибка: не удалось открыть файл телеметрии.\n", stderr);
            break;
        case READ_IO_ERROR:
            fprintf(stderr, "Ошибка чтения после строки %zu.\n", details->line);
            break;
        case READ_CLOSE_ERROR:
            fputs("Ошибка: не удалось закрыть входной файл.\n", stderr);
            break;
        case READ_BAD_LINE:
            fprintf(stderr, "Ошибка в строке %zu: ожидается T,K,X. "
                    "Проверьте поля и длину строки.\n", details->line);
            break;
        case READ_DUPLICATE:
            fprintf(stderr, "Ошибка в строке %zu: повтор измерения %d,%s.\n",
                    details->line, details->time, components[details->component]);
            break;
        case READ_EMPTY:
            fputs("Ошибка: файл не содержит записей.\n", stderr);
            break;
        case READ_INCOMPLETE:
            fprintf(stderr, "Ошибка: отсутствует измерение %d,%s.\n",
                    details->time, components[details->component]);
            break;
        case READ_OK:
            break;
    }
}
