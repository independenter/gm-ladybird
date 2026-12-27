# FIXME: Send wake-all-pending-transfers.patch upstream. RequestServer needs it to use CURLOPT_PIPEWAIT, and goes without
#        when it is missing.
# FIXME: Send wait-for-http2-stream-limit.patch upstream. It keeps curl from opening more HTTP/2 streams before the server
#        tells its limit than strict servers like www.heise.de accept.
# FIXME: Send allocate-decoders-with-memory-callbacks.patch upstream. It keeps the decoders of compressed bodies in the
#        allocator that RequestServer gives curl.
# FIXME: Send tongsuo-ntls.patch upstream or to Tongsuo. It lets curl do NTLS (TLCP) handshakes with Tongsuo.
# NB: This is vcpkg's own curl port with five more patches. To update curl, update the version in vcpkg.json here.
set(ladybird_curl_patches "${CMAKE_CURRENT_LIST_DIR}/wake-all-pending-transfers.patch" "${CMAKE_CURRENT_LIST_DIR}/wait-for-http2-stream-limit.patch" "${CMAKE_CURRENT_LIST_DIR}/pass-through-unknown-content-codings.patch" "${CMAKE_CURRENT_LIST_DIR}/allocate-decoders-with-memory-callbacks.patch" "${CMAKE_CURRENT_LIST_DIR}/tongsuo-ntls.patch")
set(CURRENT_PORT_DIR "${VCPKG_ROOT_DIR}/ports/curl")

macro(vcpkg_from_github)
    _vcpkg_from_github(${ARGN} ${ladybird_curl_patches})
endmacro()

include("${CURRENT_PORT_DIR}/portfile.cmake")
