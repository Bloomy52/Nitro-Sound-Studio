# Run by the package-gui target before installing. Input: PKG_PREFIX (CMAKE_INSTALL_PREFIX).
# Removes what the package owns from where `cmake --install` writes it, <DESTDIR><prefix>.
set(root "$ENV{DESTDIR}${PKG_PREFIX}")
file(REMOVE_RECURSE "${root}/Nitro Sound Studio.app" "${root}/cli" "${root}/README.md" "${root}/LICENSE"
     "${root}/THIRD_PARTY_NOTICES.md" "${root}/licenses")
