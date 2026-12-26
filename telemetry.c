#include "telemetry.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_LINE 255
#define INCIDENT_MAJORITY 1

const char *const components[COMP_COUNT] = {"SSD", "APP", "LOG"};

typedef enum {
    RECORD_INVALID,
    RECORD_BLANK,
    RECORD_UNKNOWN,
    RECORD_KNOWN
} RecordStatus;

typedef struct {
    int time;
    int component;
    float value;
} Record;

static char *trim(char *field);
static RecordStatus parse_record(char *line, Record *record);
static ReadStatus read_records(FILE *file, Telemetry *data, ReadDetails *details);
static ReadStatus check_complete(const Telemetry *data, ReadDetails *details);

ReadStatus read_telemetry(const char *path, Telemetry *data, ReadDetails *details)
{
    FILE *file;
    ReadStatus status;

    *data = (Telemetry){0};
    *details = (ReadDetails){0};
    file = fopen(path, "r");
    if (file == NULL) {
        return READ_OPEN_ERROR;
    }

    status = read_records(file, data, details);
    if (fclose(file) != 0 && status == READ_OK) {
        status = READ_CLOSE_ERROR;
    }
    if (status == READ_OK) {
        status = check_complete(data, details);
    }
    return status;
}

static ReadStatus read_records(FILE *file, Telemetry *data, ReadDetails *details)
{
    /* Место для 255 байт строки, CRLF и завершающего нуля. */
    char line[MAX_LINE + 3];
    char *start;
    size_t length;
    Record record;
    RecordStatus status;
    int row, col;

    for (;;) {
        /* Ищем ноль, добавленный fgets, с конца буфера. Так видны нули в файле. */
        memset(line, 1, sizeof line);
        if (fgets(line, sizeof line, file) == NULL) {
            break;
        }
        ++details->line;
        length = sizeof line - 1;
        while (line[length] != '\0') {
            --length;
        }
        if (memchr(line, '\0', length) != NULL) {
            return READ_BAD_LINE;
        }
        if (length > 0 && line[length - 1] == '\n') {
            --length;
        }
        if (length > 0 && line[length - 1] == '\r') {
            --length;
        }
        if (length > MAX_LINE) {
            return READ_BAD_LINE;
        }
        line[length] = '\0';

        start = line;
        if (details->line == 1 && strncmp(line, "\xef\xbb\xbf", 3) == 0) {
            start += 3;
        }
        status = parse_record(start, &record);
        if (status == RECORD_INVALID) {
            return READ_BAD_LINE;
        }
        if (status == RECORD_BLANK) {
            continue;
        }
        if (status == RECORD_UNKNOWN) {
            ++data->skipped;
            continue;
        }

        /* parse_record уже проверил T и нашёл индекс известного компонента. */
        row = record.time - 1;
        col = record.component;
        if (data->seen[row][col] || data->accepted >= POINTS_COUNT * COMP_COUNT) {
            details->time = record.time;
            details->component = col;
            return READ_DUPLICATE;
        }
        data->x[row][col] = record.value;
        data->seen[row][col] = 1;
        ++data->accepted;
    }
    return ferror(file) ? READ_IO_ERROR : READ_OK;
}

static char *trim(char *field)
{
    char *end;

    while (*field == ' ' || *field == '\t') {
        ++field;
    }
    end = field + strlen(field);
    while (end > field && (end[-1] == ' ' || end[-1] == '\t')) {
        --end;
    }
    *end = '\0';
    return field;
}

static RecordStatus parse_record(char *line, Record *record)
{
    char *time_field, *code, *value_field, *end;
    long time;
    double value;
    int c;

    time_field = trim(line);
    if (*time_field == '\0') {
        return RECORD_BLANK;
    }

    code = strchr(time_field, ',');
    if (code == NULL) {
        return RECORD_INVALID;
    }
    *code++ = '\0';
    value_field = strchr(code, ',');
    if (value_field == NULL) {
        return RECORD_INVALID;
    }
    *value_field++ = '\0';

    time_field = trim(time_field);
    code = trim(code);
    value_field = trim(value_field);

    if (strspn(time_field, "0123456789") != strlen(time_field)) {
        return RECORD_INVALID;
    }
    errno = 0;
    time = strtol(time_field, &end, 10);
    if (end == time_field || *end != '\0' || errno == ERANGE ||
        time < 1 || time > POINTS_COUNT) {
        return RECORD_INVALID;
    }
    if (*code == '\0' || strspn(code, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != strlen(code)) {
        return RECORD_INVALID;
    }

    /* Разрешаем десятичную запись, включая знак и показатель степени. */
    if (strspn(value_field, "0123456789.+-eE") != strlen(value_field)) {
        return RECORD_INVALID;
    }
    errno = 0;
    value = strtod(value_field, &end);
    if (end == value_field || *end != '\0' || errno == ERANGE ||
        !isfinite(value) || value < 0.0 || value > 100.0) {
        return RECORD_INVALID;
    }

    for (c = 0; c < COMP_COUNT; ++c) {
        if (strcmp(code, components[c]) == 0) {
            record->time = (int)time;
            record->component = c;
            record->value = (float)value;
            return RECORD_KNOWN;
        }
    }
    return RECORD_UNKNOWN;
}

static ReadStatus check_complete(const Telemetry *data, ReadDetails *details)
{
    int row, col;

    if (data->accepted == 0 && data->skipped == 0) {
        return READ_EMPTY;
    }
    for (row = 0; row < POINTS_COUNT; ++row) {
        for (col = 0; col < COMP_COUNT; ++col) {
            if (!data->seen[row][col]) {
                details->time = row + 1;
                details->component = col;
                return READ_INCOMPLETE;
            }
        }
    }
    return READ_OK;
}

/* Возвращает нормированную разность двух отсчётов при d > 0. */
float calc_q(float x_curr, float x_prev, float d)
{
    return (x_curr - x_prev) / d;
}

/* Сравнивает два доступных значения Q при eps >= 0. */
int check_state(float q_curr, float q_prev, float eps)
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
int check_incident(const int states[], int n)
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
Incident make_incident(int time, const int states[], const float q[])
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
