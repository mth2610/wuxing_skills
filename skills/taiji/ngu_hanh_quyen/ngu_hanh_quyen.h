#ifndef SKILLS_TAIJI_NGU_HANH_QUYEN_H
#define SKILLS_TAIJI_NGU_HANH_QUYEN_H

#include <stdbool.h>

/* Story flag bits unlocked inside Chương I (Lam Kinh). */
#define NHQ_STORY_FLAG_QI_AWAKENED 34
#define NHQ_STORY_FLAG_MASTERED    35

bool NguHanhQuyen_IsActive(int agentId);
void NguHanhQuyen_ResetState(void);

#endif /* SKILLS_TAIJI_NGU_HANH_QUYEN_H */
