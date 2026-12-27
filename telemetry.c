#include "telemetry.h"

#include <errno.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_LINE 1024
#define SINGLE_ALARM 1

const char *const names[COMPONENTS] = {"RPC", "NIC", "HDD"};

typedef struct {
    int component;
    int time;
    float value;
} Record;

static char *trim(char *text);
static char *next_field(char **cursor);
static ReadStatus parse_record(char **cursor, Record *record);
static ReadStatus read_records(FILE *file, Telemetry *data, Position *pos);
static Stats summarize(const double values[], int n);

/* Убирает пробелы и табуляцию только по краям поля. */
static char *trim(char *text)
{
    char *end;

    text += strspn(text, " \t");
    end = text + strlen(text);
    while (end > text && (end[-1] == ' ' || end[-1] == '\t')) {
        --end;
    }
    *end = '\0';
    return text;
}

/* Отделяет одно поле. Пустое поле сохраняется, поэтому сдвига троек нет. */
static char *next_field(char **cursor)
{
    char *start = *cursor;
    char *separator;

    if (start == NULL) {
        return NULL;
    }
    separator = strchr(start, ';');
    if (separator != NULL) {
        *separator = '\0';
        *cursor = separator + 1;
    } else {
        *cursor = NULL;
    }
    return trim(start);
}

/* Читает ровно три поля K, T, X и проверяет их до обращения к таблице. */
static ReadStatus parse_record(char **cursor, Record *record)
{
    char *code = next_field(cursor);
    char *time = next_field(cursor);
    char *value = next_field(cursor);
    char *end;
    int c;
    long t;
    double x;

    if (!code || !time || !value || !*code || !*time || !*value) {
        return BAD_RECORD;
    }
    for (c = 0; c < COMPONENTS; ++c) {
        if (strcmp(code, names[c]) == 0) {
            break;
        }
    }
    if (c == COMPONENTS) {
        return UNKNOWN_CODE;
    }
    if (time[strspn(time, "0123456789")] != '\0' ||
        value[strspn(value, "0123456789.+-eE")] != '\0') {
        return BAD_RECORD;
    }
    errno = 0;
    t = strtol(time, &end, 10);
    if (errno == ERANGE || *end != '\0' || t < 1 || t > POINTS) {
        return BAD_RECORD;
    }
    errno = 0;
    x = strtod(value, &end);
    if (errno == ERANGE || end == value || *end != '\0' ||
        !isfinite(x) || fabs(x) > FLT_MAX || (x != 0 && (float)x == 0)) {
        return BAD_RECORD;
    }
    record->component = c;
    record->time = (int)t;
    record->value = (float)x;
    return READ_OK;
}

/* Одна строка может содержать несколько полных троек, как в карточке. */
static ReadStatus read_records(FILE *file, Telemetry *data, Position *pos)
{
    char line[MAX_LINE + 3];
    char *cursor;
    size_t length;
    Record record;
    ReadStatus status;
    int t, c;

    for (;;) {
        /* Ищем последний ноль от fgets, чтобы заметить нулевой байт внутри. */
        memset(line, 1, sizeof line);
        if (!fgets(line, sizeof line, file)) {
            break;
        }
        ++pos->line;
        pos->record = 0;
        length = sizeof line - 1;
        while (line[length] != '\0') {
            --length;
        }
        if (memchr(line, '\0', length)) {
            return BAD_LINE;
        }
        if (length && line[length - 1] == '\n') {
            --length;
        }
        if (length && line[length - 1] == '\r') {
            --length;
        }
        if (length > MAX_LINE) {
            return BAD_LINE;
        }
        line[length] = '\0';
        cursor = line;
        if (pos->line == 1 && strncmp(line, "\xef\xbb\xbf", 3) == 0) {
            cursor += 3;
        }
        cursor = trim(cursor);
        if (!*cursor) {
            continue;
        }
        while (cursor != NULL) {
            ++pos->record;
            status = parse_record(&cursor, &record);
            if (status != READ_OK) {
                return status;
            }
            t = record.time - 1;
            c = record.component;
            if (data->seen[t][c] || data->count >= POINTS * COMPONENTS) {
                return DUPLICATE;
            }
            data->x[t][c] = record.value;
            data->seen[t][c] = 1;
            ++data->count;
        }
    }
    if (ferror(file)) {
        return IO_ERROR;
    }
    return data->count ? READ_OK : EMPTY_FILE;
}

ReadStatus read_telemetry(const char *path, Telemetry *data, Position *pos)
{
    FILE *file;
    ReadStatus status;

    *data = (Telemetry){0};
    *pos = (Position){0};
    file = fopen(path, "r");
    if (file == NULL) {
        return OPEN_ERROR;
    }
    status = read_records(file, data, pos);
    if (fclose(file) != 0 && status == READ_OK) {
        return CLOSE_ERROR;
    }
    return status;
}

double calc_q(double current, double previous)
{
    if (!isfinite(current) || !isfinite(previous) || current <= 0 || previous <= 0) {
        return NAN;
    }
    /* Оба исходных значения имеют тип float, отношение вычисляем в double. */
    return log(current / previous);
}

State check_state(double q, double low, double high)
{
    if (!isfinite(q)) {
        return INVALID_PAIR;
    }
    return (q < low || q > high) ? ALARM : NORMAL;
}

int check_incident(const State states[COMPONENTS])
{
    int c, problem = -1;
    int normal_count = 0, alarm_count = 0;

    for (c = 0; c < COMPONENTS; ++c) {
        if (states[c] == NORMAL) {
            ++normal_count;
        } else if (states[c] == ALARM) {
            ++alarm_count;
            problem = c;
        }
    }
    return (alarm_count == 1 && normal_count == 2) ? problem : -1;
}

/* В массив передаются только имеющиеся X или вычисленные Q. */
static Stats summarize(const double values[], int n)
{
    Stats result = {0};
    int i;
    double sum = 0;

    if (n == 0) {
        return result;
    }
    result.n = n;
    result.min = result.max = values[0];
    for (i = 0; i < n; ++i) {
        if (values[i] < result.min) {
            result.min = values[i];
        }
        if (values[i] > result.max) {
            result.max = values[i];
        }
        sum += values[i];
    }
    result.mean = sum / n;
    result.range = result.max - result.min;
    return result;
}

int analyze(const Telemetry *data, int k, Report *report)
{
    int t, c, problem, nx, nq;
    double x_values[POINTS], q_values[POINTS];
    double q;
    Incident *event;

    if (k < 1 || k >= POINTS) {
        return 0;
    }
    *report = (Report){0};
    for (c = 0; c < COMPONENTS; ++c) {
        nx = nq = 0;
        for (t = 0; t < POINTS; ++t) {
            report->q[t][c] = NAN;
            report->state[t][c] = NO_DATA;
            if (!data->seen[t][c]) {
                continue;
            }
            x_values[nx++] = data->x[t][c];
            /* Смотрим именно на t-k. Пропуски не сдвигают временной ряд. */
            if (t < k || !data->seen[t - k][c]) {
                continue;
            }
            q = calc_q(data->x[t][c], data->x[t - k][c]);
            report->q[t][c] = q;
            report->state[t][c] = check_state(q, -LIMIT, LIMIT);
            if (isfinite(q)) {
                q_values[nq++] = q;
            }
        }
        report->x_stats[c] = summarize(x_values, nx);
        report->q_stats[c] = summarize(q_values, nq);
    }

    /* На один отсчёт приходится не более одной записи в журнале. */
    for (t = 0; t < POINTS; ++t) {
        problem = check_incident(report->state[t]);
        if (problem >= 0) {
            event = &report->incidents[report->count++];
            event->time = t + 1;
            event->type = SINGLE_ALARM;
            event->value = (float)report->q[t][problem];
        }
    }
    return 1;
}

int save_incidents(const char *path, const Report *report)
{
    FILE *file;
    int i, ok;
    const Incident *event;

    file = fopen(path, "w");
    if (file == NULL) {
        return 0;
    }
    ok = fprintf(file, "time;type;value\n") > 0;
    for (i = 0; ok && i < report->count; ++i) {
        event = &report->incidents[i];
        ok = fprintf(file, "%d;%d;%.9g\n", event->time, event->type, event->value) > 0;
    }
    if (fclose(file) != 0) {
        ok = 0;
    }
    return ok;
}
