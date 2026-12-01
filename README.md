# lncomm

Rádio comunicação por voz (push-to-talk) sobre UDP.

| Diretório | Conteúdo |
|-----------|----------|
| `server/` | Daemon Linux em C++20, sem Qt nem outras dependências (`epoll`, `recvmmsg`/`sendmmsg`) |
| `client/` | Aplicação gráfica em C++20 e Qt 6 (Widgets, Network e Multimedia), para Windows e Linux/X11 |
| `common/` | Biblioteca usada pelos dois: protocolo, criptografia e codec de áudio |

`server/` e `client/` são projetos CMake independentes; ambos precisam de
`common/` ao lado. O `CMakeLists.txt` da raiz permite compilar tudo junto.

## Compilação

### Servidor (Linux)

Requer CMake 3.21+ e GCC 11+ (ou Clang equivalente).

```sh
cmake -S server -B build-server -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr/local
cmake --build build-server
ctest --test-dir build-server --output-on-failure
```

### Cliente

Requer CMake 3.21+ e Qt 6.4+ **com o módulo Qt Multimedia**, que é opcional no
instalador do Qt. Ele é necessário para acessar o microfone e os alto-falantes.

Windows (ajuste o caminho do Qt; use um terminal com o compilador
correspondente ao kit, MSVC ou MinGW):

```powershell
cmake -S client -B build-client -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="C:/Qt/6.x.x/msvc2022_64"
cmake --build build-client --config Release
ctest --test-dir build-client -C Release --output-on-failure
# Copia o executável e as DLLs do Qt para dist/ (Qt 6.5+).
# O caminho do --prefix precisa ser absoluto.
cmake --install build-client --config Release --prefix "$PWD/dist"
```

#### Instalador para Windows

Requer o [Inno Setup](https://jrsoftware.org/isdl.php) 6.3 ou mais recente e o
kit **MinGW** do Qt 6.11 ou mais recente. Ajuste os caminhos do Qt:

```powershell
$env:Path = "C:\Qt\Tools\CMake_64\bin;C:\Qt\Tools\Ninja;C:\Qt\Tools\mingw1310_64\bin;C:\Qt\6.11.1\mingw_64\bin;$env:Path"
cmake -S client -B build-installer -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=g++ -DCMAKE_PREFIX_PATH="C:/Qt/6.11.1/mingw_64"
cmake --build build-installer --target installer
```

O resultado é `build-installer/installer/lncomm-client-VERSÃO-setup.exe`. A
versão vem do `project()` em `client/CMakeLists.txt`; aumente-a a cada
lançamento. Se o Inno Setup não estiver em uma das pastas padrão, configure o
projeto com `-DLNCOMM_ISCC=C:/caminho/ISCC.exe`.

- **Bibliotecas:** o instalador leva o Qt, seus plugins e o runtime do MinGW, e
  copia tudo para a pasta do programa. Antes de gerá-lo, o target confere as
  DLLs importadas por todos os binários e para se alguma não estiver no pacote
  nem for um componente presente em todas as edições do Windows. A lista desses
  componentes está em `client/cmake/BuildInstaller.cmake`.
- **Áudio:** os plugins de mídia do Qt e o FFmpeg não são incluídos, porque o
  cliente não precisa deles e eles exigem o Media Foundation, ausente nas
  edições N do Windows. Se o Media Foundation existir, o Qt pode carregá-lo, mas
  isso é opcional.
- **MSVC:** esse kit não gera o instalador, pois o Qt incluiria apenas o
  instalador do Visual C++ Redistributable, que fica no sistema.
- **Requisitos:** Windows 10 1809 ou mais recente, de 64 bits. Por padrão, a
  instalação é para todos os usuários e pede acesso de administrador, mas é
  possível instalar só para o usuário atual.
- **Início automático:** marque **Iniciar o lncomm ao entrar no Windows** para
  abrir o cliente ao iniciar a sessão. A opção vem desmarcada e vale para todos os
  usuários ou só para o atual, conforme a instalação. Nas atualizações, o
  instalador lembra a escolha; para desativar, desmarque a opção. A desinstalação
  também remove o início automático.
- **Atualização:** execute o novo instalador. Se o cliente estiver aberto, mesmo
  na bandeja, o instalador pede que ele seja encerrado pelo menu **Sair**.
  Versões do cliente anteriores à criação do instalador não são detectadas.
- **Desinstalação:** as preferências de cada usuário, **inclusive a chave de
  acesso**, são mantidas em `HKEY_CURRENT_USER\Software\lncomm`. Apague essa
  chave do Registro para removê-las.
- **Assinatura:** o instalador não é assinado digitalmente, então o Windows pode
  mostrar um aviso do SmartScreen.

Linux (nomes dos pacotes no Debian/Ubuntu):

```sh
sudo apt install build-essential cmake qt6-base-dev qt6-multimedia-dev libx11-dev
cmake -S client -B build-client -DCMAKE_BUILD_TYPE=Release
cmake --build build-client
```

## Instalação do servidor

### No servidor de produção, por SSH

Informe o destino em `server/deploy.cmake`:

```cmake
set(LNCOMM_DEPLOY_HOST "192.0.2.10")   # IP ou nome do servidor
set(LNCOMM_DEPLOY_USER "admin")        # root ou um usuário com sudo
set(LNCOMM_DEPLOY_PORT "")             # vazio = padrão do SSH
set(LNCOMM_DEPLOY_IDENTITY "")         # chave privada; vazio = padrão do SSH
set(LNCOMM_DEPLOY_RESTART OFF)         # ON = reinicia o serviço após instalar
```

Depois, compile e instale, **sem `sudo`**:

```sh
cmake --build build-server --target install
```

`cmake --install build-server` faz o mesmo, mas sem compilar antes. O arquivo é
lido a cada instalação, então mudar o endereço tem efeito imediato. Para ter
mais de um destino, crie outro arquivo igual e use uma pasta de build para cada
um, configurada com `-DLNCOMM_DEPLOY_CONFIG=/caminho/absoluto/arquivo.cmake`.

Os arquivos são copiados por `scp` para uma pasta temporária privada na home do
usuário e instalados por `ssh`. A pasta é apagada no final, mesmo se houver
erro. Se necessário, as senhas do SSH e do `sudo` são pedidas no terminal; sem
terminal (como em automações), use chave SSH e conecte como root ou com `sudo`
sem senha.

- **Primeira conexão:** o SSH mostra a impressão digital do servidor e pede
  confirmação. Confira-a antes de aceitar. Sem terminal, o servidor já precisa
  estar em `known_hosts`.
- **Compatibilidade:** antes de alterar o sistema, os executáveis são testados
  no servidor. Se não funcionarem (outra arquitetura ou glibc mais antiga), a
  instalação para. Nesse caso, compile na mesma distribuição e versão do
  servidor, ou em uma mais antiga.
- **Reinício:** com `LNCOMM_DEPLOY_RESTART` em `OFF`, a versão anterior continua
  em execução até `sudo systemctl restart lncomm-server`. Com `ON`, o serviço é
  reiniciado se estiver em execução e a configuração for válida, o que
  interrompe as conversas por alguns segundos. Um serviço parado nunca é
  iniciado.
- **No WSL:** são usadas as chaves de `~/.ssh` do Linux, e não as do Windows.
  Chaves em `/mnt/c` costumam ser recusadas por causa das permissões.
- **Pasta de build já usada com `sudo`:** ela pode conter arquivos do root, que
  causam erro de permissão. Corrija com `sudo chown -R "$USER" build-server`.
- Instale a partir do projeto `server/`. Pela raiz, o target `install` também
  instalaria o cliente nesta máquina, se ele tiver sido incluído no build.

### Nesta máquina

Deixe `LNCOMM_DEPLOY_HOST` vazio e execute:

```sh
cmake --build build-server
sudo cmake --install build-server
```

### O que é instalado

As regras são as mesmas nos dois casos, pois ambos usam o script gerado a partir
de `server/cmake/install.sh.in`. O sistema de destino não precisa ter o CMake.

| Arquivo | Destino |
|---------|---------|
| Servidor e ferramenta de usuários | `/usr/local/bin/lncomm-server` e `/usr/local/bin/lncomm-users` (seguem o prefixo) |
| `server.conf`, `channels.conf`, `users.conf` | `/etc/lncomm/` |
| Serviço do systemd | `/usr/lib/systemd/system/lncomm-server.service` (`/lib/systemd/system` se o outro diretório não existir) |
| Definição do usuário do serviço | `/usr/lib/sysusers.d/lncomm.conf` |

A instalação também:

- cria o usuário de sistema `lncomm`, se necessário, com o `systemd-sysusers`.
  Sem essa ferramenta, ela para e mostra o comando `useradd` a executar;
- cria `/etc/lncomm`, se não existir (`root:lncomm`, 0750), e os arquivos que
  faltarem nele (`root:lncomm`, 0640). **O que já existe não é alterado**, nem
  o conteúdo nem as permissões, então é seguro reinstalar para atualizar;
- executa `systemctl daemon-reload`, mas não habilita nem inicia o serviço, que
  só funciona depois do cadastro de pelo menos um usuário.

### Primeira configuração

Na primeira instalação, o `users.conf` é criado **sem usuários**, só com
comentários que explicam como usar o `lncomm-users`.

No servidor, defina os canais, cadastre os usuários e inicie o serviço:

```sh
sudoedit /etc/lncomm/channels.conf
sudo lncomm-users add "Supervisor" --admin
sudo lncomm-users add "Operador 1" --channels "Geral, Operações"
sudo lncomm-server --check         # valida a configuração

sudo systemctl enable --now lncomm-server
journalctl -u lncomm-server -f
```

Para atualizar, compile e instale de novo. Se `LNCOMM_DEPLOY_RESTART` estiver em
`OFF`, execute também `sudo systemctl restart lncomm-server` no servidor.

Os diretórios de instalação podem ser alterados ao configurar o projeto, com
`-DLNCOMM_CONFIG_DIR=`, `-DLNCOMM_SYSTEMD_UNIT_DIR=` e `-DLNCOMM_SYSUSERS_DIR=`
(caminhos absolutos). Com `DESTDIR`, usado para criar pacotes, os arquivos são
apenas copiados nesta máquina, mesmo com `LNCOMM_DEPLOY_HOST` preenchido: o usuário, os donos dos arquivos e o `daemon-reload` ficam a
cargo do pacote.

Libere a porta UDP (padrão: 45000) no firewall. Para usar sem systemd, execute
`lncomm-server --daemon --pidfile ARQUIVO`; os registros vão para o syslog.

### Gerenciamento de usuários

A ferramenta `lncomm-users` edita o `users.conf` e gera as chaves:

| Comando | Ação |
|---------|------|
| `sudo lncomm-users list` | Lista os usuários, sem mostrar as chaves |
| `sudo lncomm-users show NOME` | Mostra os dados do usuário, **inclusive a chave** |
| `sudo lncomm-users add NOME --admin` | Cadastra um administrador e mostra a chave gerada |
| `sudo lncomm-users add NOME --channels "A, B"` | Cadastra um usuário comum e mostra a chave gerada |
| `sudo lncomm-users modify NOME --admin` | Transforma o usuário em administrador |
| `sudo lncomm-users modify NOME --channels "A, B"` | Transforma em usuário comum e **substitui** a lista de canais |
| `sudo lncomm-users new-key NOME` | Troca a chave; a anterior deixa de valer |
| `sudo lncomm-users remove NOME` | Remove o usuário |

Use aspas em nomes com espaços. **As alterações, inclusive remoções e trocas de
chave, só valem depois que o servidor recarrega a configuração.** Para fazer isso
no mesmo comando, acrescente `--reload`; para fazer depois, execute
`sudo systemctl reload lncomm-server`.

- Comentários e formatação do arquivo são mantidos, assim como dono, grupo e
  permissões. A gravação é atômica, e execuções simultâneas da ferramenta
  esperam umas pelas outras. Não a use com o arquivo aberto em um editor, que
  pode desfazer a alteração ao salvar.
- Uma alteração que tornaria inválido um arquivo válido é recusada, inclusive
  remover o único usuário. Se o arquivo já tinha problemas, a alteração é
  gravada com um aviso, para que possam ser corrigidos aos poucos.
- O arquivo é localizado pelo `users_file` do `server.conf`. Para usar outro
  `server.conf`, informe `--config`.
- Códigos de saída: 0 (sucesso), 1 (erro) e 2 (uso incorreto). Com `--reload`,
  o código 1 também indica que a alteração foi gravada, mas não aplicada.

### Configuração

`server.conf` define endereço, porta e o caminho dos outros dois arquivos.

`channels.conf` tem um canal por linha:

```
Geral
Operações
```

`users.conf` tem uma seção por usuário:

```ini
[Supervisor]
key = <chave gerada>
type = administrador

[Operador 1]
key = <chave gerada>
type = comum
channels = Geral, Operações
```

- O administrador acessa todos os canais; o usuário comum, só os listados.
- O servidor não inicia sem usuários, com chaves repetidas ou menores que 16
  caracteres, nem com canais inexistentes.
- `sudo systemctl reload lncomm-server` aplica mudanças em canais e usuários sem
  derrubar os demais. Quem foi removido ou teve a chave trocada é desconectado.
  Se houver erro nos arquivos, a configuração em uso é mantida.
- Cada chave permite uma conexão por vez: uma nova conexão encerra a anterior.

## Uso do cliente

1. Em **Configurações…**, informe endereço, porta e chave de acesso. Se quiser,
   escolha também os dispositivos de entrada (microfone) e de saída de áudio e a
   qualidade da sua voz.
2. Escolha o canal, que será lembrado, e ajuste os volumes. O de saída controla o
   que você ouve: a cada ajuste, um beep toca no novo volume, mesmo sem conexão.
   No Windows, o beep também toca quando o volume do dispositivo de saída em uso
   é alterado no sistema, como pelas teclas de volume.
   O de entrada controla o volume da sua voz para os outros.
3. Mantenha o atalho de transmissão pressionado (padrão: `Ctrl + Shift + F9`),
   fale **depois do som de início** e solte para voltar à escuta.
4. Troque de canal com `Ctrl + Shift + Seta para cima` (canal anterior) e
   `Ctrl + Shift + Seta para baixo` (próximo canal), que também podem ser alterados.

Para trocar um atalho, clique nele e pressione a nova combinação, de pelo menos
duas teclas. `Esc` cancela.

Fechar a janela mantém o programa na bandeja do sistema. Para encerrar, clique
com o botão direito no ícone e escolha **Sair**. Se o ambiente não tiver bandeja
(como o GNOME sem extensão), fechar a janela encerra o programa, pois não
haveria como reabri-la.

Detalhes de funcionamento:

- Ao receber uma transmissão, uma tarja no topo do monitor principal mostra o
  canal e quem está falando. Ela fica acima das outras janelas, mesmo com o lncomm
  na bandeja, mas não recebe o foco nem cliques, que passam para a janela de
  baixo. Programas em tela cheia exclusiva, como alguns jogos, podem encobri-la.
- Durante a sua própria transmissão, a tarja fica vermelha e informa que você está
  transmitindo, mas só com o painel minimizado ou na bandeja.
- Ao trocar de canal pelos atalhos com o painel minimizado ou na bandeja, uma
  janela quadrada no centro do monitor principal mostra a lista, com o canal atual
  em destaque. Mantenha `Ctrl + Shift` e toque nas setas para navegar. Cada toque
  troca de canal na hora, e a janela some 2 segundos após o último. Ela também
  fica acima das outras janelas e não recebe o foco nem cliques.
- Atalhos personalizados em versões anteriores são mantidos. Se um dos novos
  atalhos padrão conflitar com eles, aparece como **Não definido** e pode ser
  configurado no painel.
- O microfone só é aberto enquanto o atalho está pressionado, e o áudio recebido
  fica mudo nesse período. Abrir o dispositivo pode levar alguns instantes.
- Cada transmissão tem um toque de sino ("tumm"), no estilo dos avisos de avião,
  ao pressionar o atalho, e outro mais grave, ao soltá-lo. Eles são ouvidos por
  quem transmite e pelos demais clientes do canal, cada um no seu volume. Quem
  estiver transmitindo não ouve os sons dos outros. Os sons são gerados pelo
  programa, sem gravações de terceiros.
- A voz só é enviada cerca de 320 ms após o início da captura, sobre a ressonância
  do som de início; o que for dito antes disso é descartado. Para quem transmite,
  esse som é encurtado para 200 ms, para que o microfone não o capte.
- O som de fim leva cerca de 600 ms para ser enviado. Nesse período, quem ouve
  ainda vê a pessoa como falando. Sons próximos se misturam, sem se cortar. Ao
  trocar de canal ou desconectar, os sons pendentes somem em até 160 ms; em um
  toque rápido, o de fim pode não ser ouvido.
- Os sons fazem parte do áudio transmitido: não exigem atualizar o servidor e
  tocam também em clientes de versões anteriores. O ajuste do volume usa um beep
  diferente, que toca só neste computador e não toca durante uma transmissão.
- O beep de volume no sistema toca mesmo com a janela fechada na bandeja, e
  também se outro programa mudar o volume do dispositivo. Ele não percebe botões
  físicos que não alteram o volume no Windows, nem o volume por aplicativo do
  misturador. Não está disponível no Linux.
- O volume de entrada não altera os sons de início e de fim nem o volume do
  microfone no sistema. Em 100% (padrão), a voz é enviada como foi captada; valores menores a reduzem, e
  0% a silencia. Para aumentá-la além disso, use as configurações do sistema. A
  mudança vale na hora, inclusive durante uma transmissão.
- A qualidade da voz define a taxa de amostragem do áudio que você transmite,
  inclusive dos sons de início e de fim. Se a sua conexão estiver ruim, use uma
  taxa menor, que deixa a voz mais abafada. A escolha vale a partir da próxima
  transmissão, sem interromper a conexão, e não muda o áudio que você recebe, que
  depende da escolha de quem fala:

  | Qualidade | Rede usada para falar | Quem consegue ouvir |
  |-----------|-----------------------|---------------------|
  | 8 kHz (padrão) | cerca de 61 kbit/s | 0.2.0 ou mais recente |
  | 12 kHz | cerca de 77 kbit/s | 0.2.0 ou mais recente |
  | 16 kHz | cerca de 93 kbit/s | todas as versões |

- A troca do dispositivo de saída vale ao clicar em **OK**; a do microfone, na
  próxima transmissão. Trocar só os dispositivos não interrompe a conexão.
- Se o dispositivo escolhido for desconectado, o cliente usa o padrão do sistema,
  mas mantém a escolha e volta a usá-lo quando ele for reconectado. Se o
  microfone for desconectado durante a fala, a transmissão é encerrada.
- O servidor repassa a voz aos demais clientes **do mesmo canal**. Se várias
  pessoas falarem ao mesmo tempo, as vozes são somadas.
- Trocar de canal durante a fala encerra a transmissão.
- Os atalhos não são bloqueados para outros programas: o programa em foco também
  recebe as teclas. Escolha combinações que ele não use.
- **Windows:** se a janela em foco for de um programa executado como
  administrador, o Windows pode ocultar as teclas do lncomm.
- **Linux:** os atalhos globais exigem uma sessão X11; o Wayland não permite
  essa leitura do teclado.

## Protocolo

O formato completo está em `common/include/lncomm/protocol.h`.

**Áudio:** mono, em quadros de 20 ms, com codec ADPCM de 4 bits por amostra. Cada
quadro tem 84 bytes em 8 kHz, 124 em 12 kHz e 164 em 16 kHz. Com criptografia e
cabeçalhos UDP/IPv4, o envio por pessoa falando usa cerca de 61, 77 ou 93 kbit/s.
Em 16 kHz, é usado o IMA-ADPCM. Em 8 e 12 kHz, uma variante que ajusta a previsão
à voz em cada quadro, para que a taxa menor não aumente muito o ruído. Cada quadro
pode ser decodificado sozinho, e o cliente tem um buffer de jitter para reordenar
pacotes e disfarçar perdas. O servidor repassa o áudio sem decodificá-lo.

**Autenticação:** a chave de acesso nunca trafega. O cliente envia um
identificador derivado dela e comprova que a possui com HMAC-SHA-256, em um
desafio-resposta com valores aleatórios de uso único. O servidor também
comprova que conhece a chave.

**Criptografia:** ChaCha20-Poly1305 (RFC 8439) em todos os pacotes após o
handshake, com chaves exclusivas por sessão e por direção e proteção contra
repetição. O custo é de 32 bytes por pacote. Os testes usam vetores oficiais
das especificações.

**Perda de pacotes:** a cada segundo o cliente informa o canal escolhido e a
versão das listas que possui, e o servidor reenvia o que estiver desatualizado.

### Limites de segurança

- A criptografia vai do cliente ao servidor, e não de ponta a ponta: o servidor
  decifra e cifra novamente o áudio para cada ouvinte.
- Não há sigilo futuro (*forward secrecy*): quem gravar o tráfego e depois
  obtiver a chave de um usuário consegue decifrar as sessões dele.
- Use sempre chaves geradas por `lncomm-users` ou `lncomm-server --gen-key`
  (128 bits). Uma chave previsível pode ser
  descoberta por tentativa e erro a partir do tráfego gravado.
- As chaves ficam em texto puro no `users.conf` e nas preferências do cliente
  (Registro do Windows ou `~/.config/lncomm`). Proteja esses locais.
- A implementação das primitivas é própria, para não exigir dependências, e não
  passou por auditoria externa.
