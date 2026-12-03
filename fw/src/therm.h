/* Thermistor and RTD models: temperature from resistance, with up to three user points. */
#ifndef THERM_H
#define THERM_H
#include <stdbool.h>

#define TH_TYPES 12
extern const char *const therm_name[TH_TYPES];

/* deg C, or NAN outside the model's range. Uses the user points in g_set when they belong to type. */
float therm_temp(int type, float ohm);
float therm_model(int type, float ohm);         /* without user points */
float therm_ohm(int type, float t);             /* inverse of the model, for tests and the help text */
/* Add a point: the part is at t now and reads ohm. Returns the number of points. */
int therm_add_point(float ohm, float t);
void therm_clear(void);
#endif
