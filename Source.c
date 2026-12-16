#include <locale.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define POINTS_COUNT 5
#define COMP_COUNT 3
#define K_PARAM 1
#define D_PARAM 25.0f
#define EPS 1e-4f
#define INCIDENT_MAJORITY 1

enum State {
    ST_DECLINE = -1,
    ST_NORM = 0,
    ST_GROWTH = 1,
    ST_UNAVAILABLE = 2
};

typedef struct {
    int time;
    int type;
    int count;
    float value;
} Incident;

static const char *const components[COMP_COUNT] = { "SSD", "APP", "LOG" };

static int read_telemetry(float x[][COMP_COUNT]);
static float calc_q(float x_curr, float x_prev, float d);
static int check_state(float q_curr, float q_prev, float eps);
static int check_incident(const int states[], int n);
static Incident make_incident(int time, const int states[], const float q[]);
static const char *state_name(int state);
static void print_telemetry(float x[][COMP_COUNT]);
static void print_q(float q[][COMP_COUNT]);
static void print_states(int states[][COMP_COUNT]);
static void print_incidents(const Incident incidents[], int incident_count);

int main(void)
{
    float x[POINTS_COUNT][COMP_COUNT];
    float q[POINTS_COUNT][COMP_COUNT] = {{0.0f}};
    int states[POINTS_COUNT][COMP_COUNT];
    Incident incidents[POINTS_COUNT - K_PARAM];
    int incident_count = 0;
    int t, c;

    setlocale(LC_ALL, "");
    setlocale(LC_NUMERIC, "C");

    puts("Контроль облачной инфраструктуры (вариант 7, КТ1)");
    puts("Программа анализирует телеметрию SSD, APP и LOG и регистрирует инциденты.");

    if (!read_telemetry(x)) {
        fputs("Ошибка: некорректный набор телеметрии.\n", stderr);
        return EXIT_FAILURE;
    }

    for (t = 0; t < POINTS_COUNT; ++t) {
        for (c = 0; c < COMP_COUNT; ++c) {
            if (t >= K_PARAM) {
                q[t][c] = calc_q(x[t][c], x[t - K_PARAM][c], D_PARAM);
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

    print_telemetry(x);
    print_q(q);
    print_states(states);
    print_incidents(incidents, incident_count);
    return EXIT_SUCCESS;
}

/* Заглушка для КТ1: разбирает встроенную строку вместо чтения файла.
   Запись отсчёта t сохраняется в строке x[t - 1].
   Возвращает 1 при полном наборе известных компонентов, иначе 0. */
static int read_telemetry(float x[][COMP_COUNT])
{
    static const char sample[] =
        "5,LOG,32.6,1,APP,57.4,2,UNK,72.0,2,APP,55.4,1,SSD,41.9,"
        "5,SSD,49.3,5,UNK,75.0,3,SSD,48.3,3,APP,53.4,4,APP,51.4,"
        "2,LOG,29.5,2,SSD,47.8,4,SSD,48.8,4,LOG,33.4,5,APP,54.8,"
        "1,LOG,30.2,3,LOG,34.1";
    int seen[POINTS_COUNT][COMP_COUNT] = {{0}};
    const char *record = sample;
    char component[16];
    float value;
    int t, c, consumed;

    for (;;) {
        if (sscanf(record, "%d,%15[^,],%f%n", &t, component, &value,
                   &consumed) != 3 ||
            t < 1 || t > POINTS_COUNT ||
            !isfinite(value) || value < 0.0f || value > 100.0f) {
            return 0;
        }

        --t;
        for (c = 0; c < COMP_COUNT; ++c) {
            if (strcmp(component, components[c]) == 0) {
                if (seen[t][c]) {
                    return 0;
                }
                x[t][c] = value;
                seen[t][c] = 1;
                break;
            }
        }

        record += consumed;
        if (*record == '\0') {
            break;
        }
        if (*record != ',') {
            return 0;
        }
        ++record;
    }

    for (t = 0; t < POINTS_COUNT; ++t) {
        for (c = 0; c < COMP_COUNT; ++c) {
            if (!seen[t][c]) {
                return 0;
            }
        }
    }
    return 1;
}

/* Возвращает нормированную разность двух отсчётов при d > 0. */
static float calc_q(float x_curr, float x_prev, float d)
{
    return (x_curr - x_prev) / d;
}

/* Сравнивает два доступных значения Q при eps >= 0. */
static int check_state(float q_curr, float q_prev, float eps)
{
    float diff = q_curr - q_prev;

    if (diff > eps) {
        return ST_GROWTH;
    }
    if (diff < -eps) {
        return ST_DECLINE;
    }
    return ST_NORM;
}

/* Возвращает 1, если проблемное состояние у большинства из n компонентов. */
static int check_incident(const int states[], int n)
{
    int problem = 0;
    int c;

    for (c = 0; c < n; ++c) {
        if (states[c] == ST_GROWTH || states[c] == ST_DECLINE) {
            ++problem;
        }
    }
    return problem > n / 2;
}

/* Формирует запись после срабатывания правила большинства. */
static Incident make_incident(int time, const int states[], const float q[])
{
    Incident incident = {time, INCIDENT_MAJORITY, 0, 0.0f};
    int c;

    for (c = 0; c < COMP_COUNT; ++c) {
        if (states[c] == ST_GROWTH || states[c] == ST_DECLINE) {
            if (incident.count == 0 || fabsf(q[c]) > fabsf(incident.value)) {
                incident.value = q[c];
            }
            ++incident.count;
        }
    }
    return incident;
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
        printf("%d | %.1f | %.1f | %.1f\n", t + 1, x[t][0], x[t][1], x[t][2]);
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
