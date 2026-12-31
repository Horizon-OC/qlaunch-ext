/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#include "S2List.hpp"
#include "S2Kit.hpp"

void S2List::Read(const JxDoc &d)
{
    const int obj = Jx::ObjGet(d, 0, "scroll");
    s_config.margin = S2Kit::NumOr(d, obj, "margin", 64.0f);
    s_config.lockShare = S2Kit::NumOr(d, obj, "lockShare", 0.25f);
    s_config.glideStep = S2Kit::NumOr(d, obj, "glideStep", 32.0f);
}
