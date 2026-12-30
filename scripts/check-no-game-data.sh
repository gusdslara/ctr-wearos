#!/usr/bin/env bash
# Gate "no game data": falha se algum pacote de release contiver dados do jogo.
#
# Uso: scripts/check-no-game-data.sh <arquivo.apk|.zip|.tar.gz|.tgz> [...]
#
# Regra do projeto ("bring your own ROM"): nenhum binário distribuído traz disco, BIGFILE,
# XA/STR/HWL ou executável do jogo. O disco entra no aparelho pelo usuário.
# Rodado pelo workflow de release antes do upload e, à mão, contra os APKs assinados localmente.
#
# Bloqueia, por nome de entrada (sem diferenciar maiúsculas):
#   extensões .bin .cue .chd .iso .img .big .xa .str .hwl e nomes que começam com SCUS_
# e o marcador PERSONAL_BUILD.txt dos APKs pessoais do ./build-with-rom.sh (uso próprio, nunca publicar).
# Exceção legítima: DebugProbesKt.bin na raiz de um APK (metadado do kotlinx-coroutines).

set -euo pipefail

if [[ $# -eq 0 ]]; then
    echo "uso: $0 <arquivo.apk|.zip|.tar.gz> [...]" >&2
    exit 2
fi

BLOCKED_EXT_RE='\.(bin|cue|chd|iso|img|big|xa|str|hwl)$'
BLOCKED_NAME_RE='^(scus_|personal_build\.txt$)'

# Lista as entradas do pacote, uma por linha.
list_entries() {
    local f="$1"
    case "${f,,}" in
        *.apk|*.zip|*.aab|*.jar)
            if command -v zipinfo >/dev/null 2>&1; then
                zipinfo -1 -- "$f"
            else
                python3 -I -c 'import sys,zipfile; print("\n".join(zipfile.ZipFile(sys.argv[1]).namelist()))' "$f"
            fi
            ;;
        *.tar.gz|*.tgz)
            tar -tzf "$f"
            ;;
        *.tar)
            tar -tf "$f"
            ;;
        *)
            echo "__unsupported__"
            ;;
    esac
}

status=0
for f in "$@"; do
    if [[ ! -f "$f" ]]; then
        echo "ERRO: arquivo não encontrado: $f" >&2
        status=1
        continue
    fi

    entries="$(list_entries "$f")" || { echo "ERRO: não consegui listar $f" >&2; status=1; continue; }
    if [[ "$entries" == "__unsupported__" ]]; then
        echo "ERRO: formato não suportado pelo gate: $f" >&2
        status=1
        continue
    fi

    is_apk=0
    [[ "${f,,}" == *.apk ]] && is_apk=1

    hits=()
    while IFS= read -r entry; do
        [[ -z "$entry" || "$entry" == */ ]] && continue
        base="${entry##*/}"
        lower="${base,,}"
        if [[ "$lower" =~ $BLOCKED_EXT_RE || "$lower" =~ $BLOCKED_NAME_RE ]]; then
            if [[ $is_apk -eq 1 && "$entry" == "DebugProbesKt.bin" ]]; then
                continue
            fi
            hits+=("$entry")
        fi
    done <<< "$entries"

    if [[ ${#hits[@]} -gt 0 ]]; then
        echo "FALHOU: $f contém possíveis dados do jogo ou é um APK pessoal:" >&2
        printf '  %s\n' "${hits[@]}" >&2
        status=1
    else
        echo "ok: $f"
    fi
done

exit $status
