/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef QNX_SUBSTATION_STATIC_MODEL_H
#define QNX_SUBSTATION_STATIC_MODEL_H

#include "iec61850_model.h"

extern IedModel iedModel;
extern DataAttribute relayModel_Relay_PTOC1_StrVal_setMag_f;

#define RELAY_MODEL_TIMED_PICKUP (&relayModel_Relay_PTOC1_StrVal_setMag_f)
#define RELAY_MODEL_TIMED_PICKUP_REF "QNXSubstationRelay/PTOC1.StrVal.setMag.f"

#endif
