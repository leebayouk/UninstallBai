#pragma once

#define UB_VER_MAJOR 2
#define UB_VER_MINOR 0
#define UB_VER_PATCH 0
#define UB_VER_STR   "2.0.0"

#ifdef __cplusplus
namespace ub {

inline constexpr const char* kAppVersion = UB_VER_STR;
inline constexpr const char* kGithubRepo = "leebayouk/UninstallBai";

} // namespace ub
#endif
