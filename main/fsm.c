#include <stddef.h>
#include "fsm.h"

/* Regla general: EV_BOTON es parada de emergencia en todos los estados,
   salvo en EMERGENCIA, donde significa "rearme". */

fsm_estado_t fsm_paso(fsm_estado_t actual, fsm_evento_t ev, int32_t temp_centi,
                      const fsm_limites_t *lim)
{
    /* Sin limites coherentes no se puede controlar: lado seguro. */
    const bool lim_ok = (lim != NULL) && (lim->sp_off < lim->sp_on);

    switch (actual) {
    case FSM_INICIO:
        if (ev == EV_BOTON)      return FSM_EMERGENCIA;
        if (ev == EV_SIN_SENSOR) return FSM_FALLA;
        if (ev == EV_LISTO)      return lim_ok ? FSM_OPERANDO : FSM_FALLA;
        return FSM_INICIO;

    case FSM_OPERANDO:
        if (ev == EV_BOTON)      return FSM_EMERGENCIA;
        if (ev == EV_SIN_SENSOR) return FSM_FALLA;
        if (!lim_ok)             return FSM_FALLA;
        if (ev == EV_TEMP && temp_centi >= lim->sp_on) return FSM_ENFRIANDO;
        return FSM_OPERANDO;

    case FSM_ENFRIANDO:
        if (ev == EV_BOTON)      return FSM_EMERGENCIA;
        if (ev == EV_SIN_SENSOR) return FSM_FALLA;
        if (!lim_ok)             return FSM_FALLA;
        /* Histeresis: no basta con bajar de sp_on, hay que llegar a sp_off.
           Asi el ventilador no se prende y apaga cuando T oscila en el umbral. */
        if (ev == EV_TEMP && temp_centi <= lim->sp_off) return FSM_OPERANDO;
        return FSM_ENFRIANDO;

    case FSM_EMERGENCIA:
        /* Enclavado: ninguna lectura ni falla lo saca; solo el operador lo rearma. */
        if (ev == EV_BOTON) return FSM_OPERANDO;
        return FSM_EMERGENCIA;

    case FSM_FALLA:
        if (ev == EV_BOTON) return FSM_EMERGENCIA;
        /* Si el sensor vuelve, se retoma en OPERANDO (ventilador apagado);
           si la temperatura esta alta, la siguiente lectura pasa a ENFRIANDO. */
        if (ev == EV_TEMP && lim_ok) return FSM_OPERANDO;
        return FSM_FALLA;

    default:
        return FSM_FALLA;   /* estado corrupto: lado seguro */
    }
}

fsm_salidas_t fsm_salidas(fsm_estado_t estado)
{
    switch (estado) {
    /*                                verde          rojo           vent.  servo */
    case FSM_INICIO:     return (fsm_salidas_t){ LED_ENCENDIDO, LED_ENCENDIDO, false, 0  };
    case FSM_OPERANDO:   return (fsm_salidas_t){ LED_ENCENDIDO, LED_APAGADO,   false, 0  };
    case FSM_ENFRIANDO:  return (fsm_salidas_t){ LED_PARPADEO,  LED_APAGADO,   true,  90 };
    case FSM_EMERGENCIA: return (fsm_salidas_t){ LED_APAGADO,   LED_ENCENDIDO, false, 0  };
    case FSM_FALLA:      return (fsm_salidas_t){ LED_APAGADO,   LED_PARPADEO,  false, 0  };
    default:             return (fsm_salidas_t){ LED_APAGADO,   LED_PARPADEO,  false, 0  };
    }
}

const char *fsm_nombre(fsm_estado_t estado)
{
    switch (estado) {
    case FSM_INICIO:     return "INICIO";
    case FSM_OPERANDO:   return "OPERANDO";
    case FSM_ENFRIANDO:  return "ENFRIANDO";
    case FSM_EMERGENCIA: return "EMERGENCIA";
    case FSM_FALLA:      return "FALLA";
    default:             return "?";
    }
}
