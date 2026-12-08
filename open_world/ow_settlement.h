// open_world/ow_settlement.h
// Lit Procedural Wuxia Settlements & World Landmarks for the 5 Open-World Realms:
//   - Bạch Khê Thôn (Sông Quao): thatched cottages, wooden village archway,
//     stone lanterns, Peach-Blossom Linh Mạch dais, Dịch Trạm signpost, Martial Steles
//   - Regional Outposts across Ninh Thuận, Mẫu Sơn, Lý Sơn, Phú Quốc
// Uses PropLit_MakeMaterial (sun/moon/ambient lit models), zero unlit primitive blobs.
#ifndef OW_SETTLEMENT_H
#define OW_SETTLEMENT_H

#include "open_world/ow_types.h"
#include "raylib.h"

void OWSettlement_Init(const OWRealmDef *realm);
void OWSettlement_Draw3D(Camera3D cam);
void OWSettlement_Unload(void);

#endif // OW_SETTLEMENT_H
