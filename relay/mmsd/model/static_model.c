/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "static_model.h"

static LogicalDevice relay_ld;
static LogicalNode lln0;
static LogicalNode ptoc1;
static DataObject str_value;
static DataAttribute timed_pickup;

static void initialize_values(void)
{
    relayModel_Relay_PTOC1_StrVal_setMag_f.mmsValue = MmsValue_newFloat(1200.0f);
}

IedModel iedModel = {
    "QNXSubstation", &relay_ld, NULL, NULL, NULL, NULL, NULL, NULL, NULL, initialize_values
};

static LogicalDevice relay_ld = {
    LogicalDeviceModelType, "Relay", (ModelNode *)&iedModel, NULL,
    (ModelNode *)&lln0, NULL
};

static LogicalNode lln0 = {
    LogicalNodeModelType, "LLN0", (ModelNode *)&relay_ld, (ModelNode *)&ptoc1, NULL
};

static LogicalNode ptoc1 = {
    LogicalNodeModelType, "PTOC1", (ModelNode *)&relay_ld, NULL,
    (ModelNode *)&str_value
};

static DataObject str_value = {
    DataObjectModelType, "StrVal", (ModelNode *)&ptoc1, NULL,
    (ModelNode *)&timed_pickup, 0, -1
};

static DataAttribute timed_pickup = {
    DataAttributeModelType, "setMag", (ModelNode *)&str_value, NULL,
    (ModelNode *)&relayModel_Relay_PTOC1_StrVal_setMag_f, 0, -1,
    IEC61850_FC_SP, IEC61850_CONSTRUCTED, 0, NULL, 0
};

DataAttribute relayModel_Relay_PTOC1_StrVal_setMag_f = {
    DataAttributeModelType, "f", (ModelNode *)&timed_pickup, NULL, NULL,
    0, -1, IEC61850_FC_SP, IEC61850_FLOAT32, 0, NULL, 0
};
