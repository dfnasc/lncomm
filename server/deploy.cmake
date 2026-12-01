# Destino da instalação do servidor (cmake --install ou target install).
#
# Este arquivo é lido a cada instalação: depois de alterá-lo, não é preciso
# configurar nem compilar o projeto de novo.

# Endereço IP ou nome do servidor de produção.
# Vazio = instala nesta máquina (nesse caso, use sudo).
set(LNCOMM_DEPLOY_HOST "lncomm.codecrafter.com.br")

# Usuário do SSH: root ou um usuário com permissão de sudo no servidor.
# Vazio = padrão do SSH (~/.ssh/config ou o nome do usuário atual).
set(LNCOMM_DEPLOY_USER "root")

# Porta do SSH. Vazio = padrão do SSH (normalmente 22).
set(LNCOMM_DEPLOY_PORT "22")

# Chave privada do SSH, por exemplo "~/.ssh/id_ed25519".
# Vazio = padrão do SSH. Não coloque senhas neste arquivo: se forem
# necessárias, elas são pedidas no terminal.
set(LNCOMM_DEPLOY_IDENTITY "~/.ssh/id_ed25519")

# ON = reinicia o serviço após instalar, se ele estiver em execução e a
# configuração for válida. Isso interrompe as conversas por alguns segundos.
# OFF = a versão anterior continua em execução até o serviço ser reiniciado.
set(LNCOMM_DEPLOY_RESTART ON)
