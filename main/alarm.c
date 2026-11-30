#include <stddef.h>
#include "alarm.h"

alarm_state_t alarm_step(alarm_state_t now, int32_t temp_centi, const alarm_limits_t *lim)
{
    if (lim == NULL) return now;   /* sin limites no se decide nada */

    switch (now) {
    case ALARM_NORMAL:
        /* De NORMAL solo se sale si la temperatura llega al umbral de encendido. */
        if (temp_centi >= lim->on_centi) return ALARM_ACTIVE;
        return ALARM_NORMAL;

    case ALARM_ACTIVE:
        /* Histeresis: no basta con bajar del umbral, hay que llegar a off_centi.
           Asi el LED no parpadea cuando la temperatura oscila justo en el umbral. */
        if (temp_centi <= lim->off_centi) return ALARM_NORMAL;
        return ALARM_ACTIVE;

    default:
        return ALARM_ACTIVE;   /* estado desconocido: se elige el lado seguro (alarma) */
    }
}

const char *alarm_name(alarm_state_t s)
{
    switch (s) {
    case ALARM_NORMAL: return "NORMAL";
    case ALARM_ACTIVE: return "ALARMA";
    default:           return "?";
    }
}