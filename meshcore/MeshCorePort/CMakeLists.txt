set(MESHCORE_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../third_party/MeshCore")
set(MONOCYPHER_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../third_party/Monocypher")
if(NOT EXISTS "${MESHCORE_ROOT}/src/Mesh.cpp" OR
   NOT EXISTS "${MONOCYPHER_ROOT}/src/optional/monocypher-ed25519.c")
    message(FATAL_ERROR "Initialize the pinned MeshCore and Monocypher submodules; see docs/MeshCorePort.md")
endif()

idf_component_register(
    SRCS
        "${MESHCORE_ROOT}/src/Packet.cpp"
        "${MESHCORE_ROOT}/src/Dispatcher.cpp"
        "${MESHCORE_ROOT}/src/Mesh.cpp"
        "${MESHCORE_ROOT}/src/Utils.cpp"
        "${MESHCORE_ROOT}/src/Identity.cpp"
        "${MESHCORE_ROOT}/src/helpers/StaticPoolPacketManager.cpp"
        "${MESHCORE_ROOT}/lib/ed25519/fe.c"
        "${MESHCORE_ROOT}/lib/ed25519/ge.c"
        "${MESHCORE_ROOT}/lib/ed25519/sc.c"
        "${MESHCORE_ROOT}/lib/ed25519/sha512.c"
        "${MESHCORE_ROOT}/lib/ed25519/keypair.c"
        "${MESHCORE_ROOT}/lib/ed25519/key_exchange.c"
        "${MESHCORE_ROOT}/lib/ed25519/sign.c"
        "${MONOCYPHER_ROOT}/src/monocypher.c"
        "${MONOCYPHER_ROOT}/src/optional/monocypher-ed25519.c"
        "crypto/Ed25519.cpp"
        "adapters/RadioAdapter.cpp"
        "adapters/RandomAdapter.cpp"
    INCLUDE_DIRS "include" "compat" "${MESHCORE_ROOT}/src"
    PRIV_INCLUDE_DIRS "${MESHCORE_ROOT}/lib/ed25519"
        "${MONOCYPHER_ROOT}/src" "${MONOCYPHER_ROOT}/src/optional"
    REQUIRES mbedtls log esp_common
    PRIV_REQUIRES SX1262 esp_timer bootloader_support esp_hw_support
    WHOLE_ARCHIVE
)
# Mark only the upstream public headers as third-party/system headers, including
# for components that consume the port. Keep application diagnostics enabled.
target_include_directories(${COMPONENT_LIB} SYSTEM PUBLIC "${MESHCORE_ROOT}/src")
# Keep legacy warning exceptions scoped to this port, never the entire application.
target_compile_options(${COMPONENT_LIB} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wno-error=reorder>)
target_compile_definitions(${COMPONENT_LIB} PUBLIC MESH_DEBUG=0 MESH_PACKET_LOGGING=0 BRIDGE_DEBUG=0)
target_compile_definitions(${COMPONENT_LIB} PRIVATE ED25519_NO_SEED=1)
