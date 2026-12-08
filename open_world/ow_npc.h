// open_world/ow_npc.h
// Real 3D Modular Humanoid NPC System for Open World settlements & story mentors.
// Replaces placeholder cylinder/sphere figures with animated ModularInstance characters.
#ifndef OW_NPC_H
#define OW_NPC_H

#include "character/modular_character.h"
#include "open_world/ow_types.h"
#include "sandbox/sandbox_core.h"
#include <stdbool.h>

void OWNpc_Init(const OWRealmDef *realm);
void OWNpc_Shutdown(void);
void OWNpc_Update(const Agent *playerAgent, float dt);
void OWNpc_PrepareRender(float dt, ModularPreparedMeshFn visit, void *userData);
void OWNpc_Draw3D(Camera3D cam);
void OWNpc_DrawHUD(const Agent *playerAgent, Camera3D cam);

const char *OWNpc_GetNearbyPrompt(Vector3 playerPos);
bool        OWNpc_TryInteract(PlayerEntity *player);
bool        OWNpc_HandleTap(PlayerEntity *player, Vector2 tapScreenPos, Camera3D cam);
bool        OWNpc_GetNpcPosition(int npcId, Vector3 *outPos);

#endif // OW_NPC_H
