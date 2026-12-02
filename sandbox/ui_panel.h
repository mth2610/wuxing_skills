#ifndef UI_PANEL_H
#define UI_PANEL_H

#include "raylib.h"
#include "skills/skill_manager.h"

typedef struct {
    int activeSkillIndex;
    bool clickedOnUI;
    SkillParams currentParams;
    bool isPanelOpen;
    bool requestedBackToMenu;
} UIPanelState;

// Khởi tạo bảng điều khiển (định nghĩa các tọa độ nút bấm)
void InitUIPanel(void);

// Cập nhật trạng thái chuột và thao tác bấm, trả về trạng thái UI hiện tại
void UpdateUIPanel(Vector2 mousePos, UIPanelState *state);

// Vẽ bảng điều khiển lên màn hình 2D
void DrawUIPanel(const UIPanelState *state);

// Lấy chỉ số kỹ năng đã đăng ký thực tế tại vị trí sắp xếp thứ orderIndex
int GetSkillAtOrderIndex(int orderIndex);

// Telemetry & Help state for clean header integration
void UIPanel_SetPerformanceTelemetry(float fps, float frameTimeMs);
bool UIPanel_IsHelpOpen(void);

#endif // UI_PANEL_H
