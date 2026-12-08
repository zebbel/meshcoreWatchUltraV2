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
# Read the native capacity from its single authoritative declaration. Register
# the header as a configure dependency so incremental builds update the public
# definition (and thus the upstream class layout) when the capacity changes.
set(CONTACT_CONFIG "${CMAKE_CURRENT_LIST_DIR}/../MeshCoreStorage/include/MeshCoreStorageConfig.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CONTACT_CONFIG}")
file(READ "${CONTACT_CONFIG}" CONTACT_CONFIG_TEXT)
string(REGEX MATCH "constexpr[ \t]+size_t[ \t]+max_contacts[ \t]*=[ \t]*([1-9][0-9]*)[ \t]*;" CONTACT_CONFIG_MATCH "${CONTACT_CONFIG_TEXT}")
if(NOT CONTACT_CONFIG_MATCH)
    message(FATAL_ERROR "MeshCoreStorageConfig.h must declare max_contacts as a positive decimal integer literal")
endif()
set(CONTACT_CAPACITY "${CMAKE_MATCH_1}")
math(EXPR CONTACT_CAPACITY_REMAINDER "${CONTACT_CAPACITY} % 2")
if(CONTACT_CAPACITY GREATER 510 OR NOT CONTACT_CAPACITY_REMAINDER EQUAL 0)
    message(FATAL_ERROR "Companion v14 requires an even max_contacts from 2 to 510")
endif()
string(REGEX MATCH "constexpr[ \t]+size_t[ \t]+max_channels[ \t]*=[ \t]*([1-9][0-9]*)[ \t]*;" CHANNEL_CONFIG_MATCH "${CONTACT_CONFIG_TEXT}")
if(NOT CHANNEL_CONFIG_MATCH)
    message(FATAL_ERROR "MeshCoreStorageConfig.h must declare max_channels as a positive decimal integer literal")
endif()
set(CHANNEL_CAPACITY "${CMAKE_MATCH_1}")
if(CHANNEL_CAPACITY GREATER 255)
    message(FATAL_ERROR "Companion v14 requires max_channels from 1 to 255")
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC MAX_CONTACTS=${CONTACT_CAPACITY} MAX_GROUP_CHANNELS=${CHANNEL_CAPACITY})
# Scope compatibility warnings to upstream chat helpers, not native application code.
set_source_files_properties(${CHAT_SOURCES} PROPERTIES COMPILE_OPTIONS
    "-Wno-error=class-memaccess;-Wno-error=sign-compare;-Wno-error=format;-Wno-error=unused-parameter;-Wno-error=unused-variable")
