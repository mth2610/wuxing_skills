#ifndef SONG_CAN_PHACH_SKILL_H
#define SONG_CAN_PHACH_SKILL_H

#include "skills/skill_manager.h"

struct SkillProjectile;
void InitSongCanPhachSkill(int width, int height);
void CastSongCanPhachSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateSongCanPhachSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawSongCanPhachSkill(void);
void UnloadSongCanPhachSkill(void);
bool IsSongCanPhachSkillCoiling(void);
int GetSongCanPhachSkillProjectiles(struct SkillProjectile *out, int max);
void DeactivateSongCanPhachProjectile(int index);

#endif
