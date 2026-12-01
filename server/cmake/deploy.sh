#!/bin/bash
# Copia o pacote para o servidor de produção por scp e o instala por ssh.
# É executado por InstallServer.cmake.
#
# Uso: deploy.sh PACOTE HOST USUÁRIO PORTA CHAVE REINICIAR(0|1)
# USUÁRIO, PORTA e CHAVE podem ser vazios (usa o padrão do SSH).
set -euo pipefail

fail() {
    echo "Erro: $*" >&2
    exit 1
}

[ $# -eq 6 ] || fail "uso incorreto de deploy.sh"
package=$1 host=$2 user=$3 port=$4 identity=$5 restart=$6

# Estes valores viram argumentos do ssh e do scp. Começar com letra, número ou
# ":" (IPv6) impede que sejam interpretados como opções.
[[ $host =~ ^[A-Za-z0-9:][A-Za-z0-9._:%-]*$ ]] \
    || fail "LNCOMM_DEPLOY_HOST inválido: '$host' (informe só o IP ou o nome do servidor)"
[[ -z $user || $user =~ ^[A-Za-z0-9_][A-Za-z0-9._-]*$ ]] \
    || fail "LNCOMM_DEPLOY_USER inválido: '$user'"
[[ -z $port || ($port =~ ^[1-9][0-9]{0,4}$ && $port -le 65535) ]] \
    || fail "LNCOMM_DEPLOY_PORT inválida: '$port'"
for tool in ssh scp; do
    command -v "$tool" > /dev/null || fail "'$tool' não encontrado (instale o pacote openssh-client)"
done

# Uma única conexão é reutilizada, para que a senha do SSH (se houver) seja
# pedida só uma vez. A verificação da identidade do servidor segue o padrão.
work=$(mktemp -d)
options=(-o ControlMaster=auto -o "ControlPath=$work/ssh" -o ControlPersist=60
         -o ConnectTimeout=15)
[ -z "$user" ] || options+=(-o "User=$user")
[ -z "$port" ] || options+=(-o "Port=$port")
if [ -n "$identity" ]; then
    # O til não é expandido dentro de aspas no deploy.cmake.
    # shellcheck disable=SC2088
    [[ $identity != "~/"* ]] || identity=$HOME/${identity:2}
    [ -f "$identity" ] || fail "LNCOMM_DEPLOY_IDENTITY não encontrada: $identity"
    options+=(-i "$identity")
fi

remote_dir=
cleanup() {
    if [ -n "$remote_dir" ]; then
        ssh "${options[@]}" "$host" "rm -rf $remote_dir" < /dev/null \
            || echo "Aviso: não foi possível apagar ~/$remote_dir no servidor." >&2
    fi
    ssh "${options[@]}" -O exit "$host" > /dev/null 2>&1 || true
    rm -rf "$work"
}
trap cleanup EXIT

echo "Conectando a $host..."
# Pasta privada (0700) na home do usuário: /tmp pode estar montado com noexec.
output=$(ssh "${options[@]}" "$host" "mktemp -d .lncomm-deploy.XXXXXXXX" < /dev/null) \
    || fail "não foi possível conectar a $host por SSH ou criar a pasta temporária."
# Ignora textos que o perfil do usuário possa mostrar antes. O formato exato é
# exigido porque o nome é usado em "rm -rf".
candidate=$(printf '%s\n' "$output" | tail -n 1 | tr -d '\r')
[[ $candidate =~ ^\.lncomm-deploy\.[A-Za-z0-9]{8}$ ]] \
    || fail "resposta inesperada do servidor: $candidate"
remote_dir=$candidate

echo "Copiando os arquivos..."
scp_host=$host
[[ $host != *:* ]] || scp_host="[$host]" # IPv6
scp "${options[@]}" -q -r -p "$package" "$scp_host:$remote_dir/package" \
    || fail "a cópia por scp falhou; nada foi instalado."

echo "Instalando em $host..."
command="sh $remote_dir/package/install.sh --sudo"
[ "$restart" -eq 0 ] || command+=" --restart"
# O sudo pode pedir senha, o que exige um terminal. O make e o ninja podem
# redirecionar a entrada padrão, por isso /dev/tty é usado diretamente.
if { : < /dev/tty; } 2> /dev/null; then
    ssh "${options[@]}" -o LogLevel=ERROR -t "$host" "$command" < /dev/tty \
        || fail "a instalação em $host não foi concluída."
else
    ssh "${options[@]}" "$host" "$command" < /dev/null \
        || fail "a instalação em $host não foi concluída."
fi
echo "Instalação concluída em $host."
