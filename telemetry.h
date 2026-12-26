#ifndef TELEMETRY_H
#define TELEMETRY_H

#include <stddef.h>

#define POINTS_COUNT 5
#define COMP_COUNT 3
#define K_PARAM 1
#define D_PARAM 25.0f
#define EPS 1e-4f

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

typedef struct {
    float x[POINTS_COUNT][COMP_COUNT];
    unsigned char seen[POINTS_COUNT][COMP_COUNT];
    size_t accepted;
    size_t skipped;
} Telemetry;

typedef enum {
    READ_OK,
    READ_OPEN_ERROR,
    READ_IO_ERROR,
    READ_CLOSE_ERROR,
    READ_BAD_LINE,
    READ_DUPLICATE,
    READ_EMPTY,
    READ_INCOMPLETE
} ReadStatus;

typedef struct {
    size_t line;
    int time;
    int component;
} ReadDetails;

extern const char *const components[COMP_COUNT];

/* Заполняет data с нуля. details содержит строку ошибки или отсутствующую пару. */
ReadStatus read_telemetry(const char *path, Telemetry *data, ReadDetails *details);
float calc_q(float x_curr, float x_prev, float d);
int check_state(float q_curr, float q_prev, float eps);
int check_incident(const int states[], int n);
Incident make_incident(int time, const int states[], const float q[]);

#endif
