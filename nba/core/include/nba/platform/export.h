#ifndef NBA_CORE_INCLUDE_NBA_PLATFORM_EXPORT_H_
#define NBA_CORE_INCLUDE_NBA_PLATFORM_EXPORT_H_

// Export/import decoration shared by the portable core and its users.
//
// On Windows, symbols are imported by default and exported when building the
// library itself (NBA_CORE_EXPORTS). On other platforms ELF/Mach-O visibility
// is used, and a plain declaration is enough.

#if defined(_WIN32)
#if defined(NBA_CORE_EXPORTS)
#define NBA_API __declspec(dllexport)
#else
#define NBA_API __declspec(dllimport)
#endif
#else
#if defined(NBA_CORE_EXPORTS)
#define NBA_API __attribute__((visibility("default")))
#else
#define NBA_API
#endif
#endif

#endif  // NBA_CORE_INCLUDE_NBA_PLATFORM_EXPORT_H_
