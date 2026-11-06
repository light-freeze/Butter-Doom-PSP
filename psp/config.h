/* Hand-written replacement for chocolate-doom's CMake-generated config.h. */
#ifndef DOOMPSP_CONFIG_H
#define DOOMPSP_CONFIG_H

#define PACKAGE_NAME "Chocolate Doom"
#define PACKAGE_TARNAME "chocolate-doom"
#define PACKAGE_VERSION "3.1.1"
#define PACKAGE_STRING "Chocolate Doom 3.1.1 (PSP)"
#define PROGRAM_PREFIX "chocolate-"

/* No FluidSynth, libsamplerate or libpng on the PSP build. */
#define HAVE_DIRENT_H
#define HAVE_DECL_STRCASECMP 1
#define HAVE_DECL_STRNCASECMP 1

#endif
