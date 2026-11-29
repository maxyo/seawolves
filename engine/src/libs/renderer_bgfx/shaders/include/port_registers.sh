// The constant registers each vertex port reads, c0..c[count-1]: the size of its u_vsc array (port_vs.sh), so a
// register past it does not compile, and the count the shim uploads (src/shim/ports.cpp includes this file).
#define PORT_VSC_CAUSTIC 16
#define PORT_VSC_COASTFOAM 75 // CoastFoam foam_gpu::kRegisters (kFoamsPerDraw = 64)
#define PORT_VSC_GRASS 83
#define PORT_VSC_PARTICLES 14
#define PORT_VSC_SEA 23 // Sea2 (src/libs/sea/src/sea.cpp)
#define PORT_VSC_WORLDMAP 7
#define PORT_VSC_WDMSEA 8 // the world map's own sea model (src/libs/worldmap/src/wdm_map_sea.cpp)
