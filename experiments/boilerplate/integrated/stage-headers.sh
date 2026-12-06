#!/bin/bash
set -euo pipefail
bundle=$1
stage_header() {
    local source=$1 relative=${1#*/}
    [[ $relative =~ ^([[:alnum:]_-][[:alnum:]_.-]*/)*[[:alnum:]_-][[:alnum:]_.-]*$ ]] || return 2
    local target="bricks/$relative"
    if [[ -e $target ]]; then
        cmp "$bundle/$source" "$target"
    else
        mkdir -p -- "$(dirname "$target")"
        cp -- "$bundle/$source" "$target"
    fi
}
# Let the compiler discover transitive project includes using the bundle's
# original directory layout. Only catalog headers are copied into the project.
{
    jq -r '.[].header | "headers/" + .' components/helpers.json
    echo providers/provider_types.hpp
    while IFS= read -r header; do
        if [[ -f $bundle/providers/$header ]]; then echo "providers/$header"
        else echo "headers/$header"; fi
    done < <(jq -r '[.providers[].headers[]]|unique[]' components/emission.json)
} | sort -u > components/header-roots.txt
while IFS= read -r path; do
    [[ $path =~ ^(headers|providers)/[a-zA-Z0-9_-]+\.(h|hpp)$ && -f $bundle/$path ]] || exit 2
    printf '#include "%s"\n' "$path"
done < components/header-roots.txt > components/header-roots.cpp
# Match conditional includes controlled by the selected packages' compiler flags.
mapfile -t packages < <(jq -r '[.[].packages[]?]|unique[]' components/helpers.json)
flags=()
for package in "${packages[@]}"; do
    if pkg_flags=$(pkg-config --cflags "$package" 2>/dev/null); then
        mapfile -d '' -t package_flags < <(xargs -r printf '%s\0' <<< "$pkg_flags")
        flags+=("${package_flags[@]}")
    fi
done
(cd "$bundle" && c++ -std=c++17 -fPIC -MM -MG -MT roots -x c++ -Iproviders -Iheaders "${flags[@]}" -) \
    < components/header-roots.cpp > components/header-deps.mk
awk '{for (i=1; i<=NF; ++i) if ($i ~ /^(headers|providers)\//) print $i}' \
    components/header-deps.mk | sort -u > components/header-deps.txt
while IFS= read -r path; do
    stage_header "$path"
done < components/header-deps.txt
