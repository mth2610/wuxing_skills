#ifndef HBCP_HAN_LUU_SONG_CHUONG_SKILL_H
#define HBCP_HAN_LUU_SONG_CHUONG_SKILL_H

#include "skills/skill_manager.h"

void InitHbcpHanLuuSongChuongSkill(int width, int height);
void CastHbcpHanLuuSongChuongSkill(int agentId, Vector3 start, Vector3 target, SkillParams params);
void UpdateHbcpHanLuuSongChuongSkill(float dt, Vector3 enemyPos, float enemyRadius);
void DrawHbcpHanLuuSongChuongSkill(void);
void UnloadHbcpHanLuuSongChuongSkill(void);
bool IsHbcpHanLuuSongChuongSkillCoiling(void);
struct SkillProjectile;
int GetHbcpHanLuuSongChuongSkillProjectiles(struct SkillProjectile *out, int max);
void DeactivateHbcpHanLuuSongChuongProjectile(int index);

#endif
