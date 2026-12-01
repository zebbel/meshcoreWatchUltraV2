set(MESHCORE_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../third_party/MeshCore")
set(MONOCYPHER_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../third_party/Monocypher")
if(NOT EXISTS "${MESHCORE_ROOT}/src/Mesh.cpp" OR
   NOT EXISTS "${MONOCYPHER_ROOT}/src/optional/monocypher-ed25519.c")
    message(FATAL_ERROR "Initialize the pinned MeshCore and Monocypher submodules; see docs/MeshCorePort.md")
endif()

# Compile upstream chat helpers directly, not a local copy.
set(CHAT_SOURCES
    "${MESHCORE_ROOT}/src/helpers/BaseChatMesh.cpp"
    "${MESHCORE_ROOT}/src/helpers/AdvertDataHelpers.cpp"
    "${MESHCORE_ROOT}/src/helpers/TxtDataHelpers.cpp"
)
foreach(chat_source IN LISTS CHAT_SOURCES)
    if(NOT EXISTS "${chat_source}")
        message(FATAL_ERROR "Upstream chat helper missing: ${chat_source}")
    endif()
endforeach()

idf_component_register(
    SRCS
        "${MESHCORE_ROOT}/src/Packet.cpp"
        "${MESHCORE_ROOT}/src/Dispatcher.cpp"
        "${MESHCORE_ROOT}/src/Mesh.cpp"
        "${MESHCORE_ROOT}/src/Utils.cpp"
        "${MESHCORE_ROOT}/src/Identity.cpp"
        "${MESHCORE_ROOT}/src/helpers/StaticPoolPacketManager.cpp"
        ${CHAT_SOURCES}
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
    INCLUDE_DIRS "include" "compat" "compat/chat" "${MESHCORE_ROOT}/src"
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

# BaseChatMesh contains fixed-size arrays. Keep class layout identical in every
# translation unit that includes it, including consumers of this component.
target_compile_definitions(${COMPONENT_LIB} PUBLIC MAX_CONTACTS=400 MAX_GROUP_CHANNELS=40)
# Scope compatibility warnings to upstream chat helpers, not native application code.
set_source_files_properties(${CHAT_SOURCES} PROPERTIES COMPILE_OPTIONS
    "-Wno-error=class-memaccess;-Wno-error=sign-compare;-Wno-error=format;-Wno-error=unused-parameter;-Wno-error=unused-variable")
