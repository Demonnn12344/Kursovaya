#ifndef TELEMETRY_H
#define TELEMETRY_H

#include <stddef.h>

#define POINTS 5
#define COMPONENTS 3
#define DEFAULT_K 3
#define LIMIT 1.5

typedef enum { NO_DATA, INVALID_PAIR, NORMAL, ALARM } State;

typedef struct {
    int time;
    int type;
    float value;
} Incident;

typedef struct {
    float x[POINTS][COMPONENTS];
    int seen[POINTS][COMPONENTS];
    int count;
} Telemetry;

typedef struct {
    int n;
    double min, max, mean, range;
} Stats;

typedef struct {
    double q[POINTS][COMPONENTS];
    State state[POINTS][COMPONENTS];
    Incident incidents[POINTS];
    int count;
    Stats x_stats[COMPONENTS], q_stats[COMPONENTS];
} Report;

typedef enum {
    READ_OK, OPEN_ERROR, IO_ERROR, CLOSE_ERROR, EMPTY_FILE,
    BAD_LINE, BAD_RECORD, UNKNOWN_CODE, DUPLICATE
} ReadStatus;

typedef struct {
    size_t line;
    int record;
} Position;

extern const char *const names[COMPONENTS];

/* Читает файл. При ошибке в данных pos указывает строку и номер тройки. */
ReadStatus read_telemetry(const char *path, Telemetry *data, Position *pos);

/* Возвращает натуральный логарифм отношения или NAN при неверной паре. */
double calc_q(double current, double previous);

/* Проверяет замкнутый интервал [low, high]. */
State check_state(double q, double low, double high);

/* Индекс единственного проблемного компонента или -1, если инцидента нет. */
int check_incident(const State states[COMPONENTS]);

/* При допустимом шаге заполняет отчёт заново и возвращает 1. */
int analyze(const Telemetry *data, int k, Report *report);

/* Записывает журнал текущего расчёта. Возвращает 1 при успехе. */
int save_incidents(const char *path, const Report *report);

#endif
