#pragma once

#define UB_VER_MAJOR 1
#define UB_VER_MINOR 3
#define UB_VER_PATCH 11
#define UB_VER_STR   "1.3.11"

#ifdef __cplusplus
namespace ub {

inline constexpr const char* kAppVersion = UB_VER_STR;
inline constexpr const char* kGithubRepo = "leebayouk/UninstallBai";

} // namespace ub
#endif
