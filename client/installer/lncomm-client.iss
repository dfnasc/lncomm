; Instalador do cliente lncomm para Windows (Inno Setup 6.3 ou mais recente).
;
; Nao compile este arquivo diretamente. Use o target "installer" do CMake, que
; monta o pacote, confere as bibliotecas e informa os valores abaixo:
;   cmake --build build-client --target installer
;
; Comentarios sem acentos para nao depender da codificacao do arquivo.

#ifndef AppVersion
  #error Use o target "installer" do CMake (AppVersion nao foi definido)
#endif
#ifndef PackageDir
  #error Use o target "installer" do CMake (PackageDir nao foi definido)
#endif
#ifndef OutputDir
  #error Use o target "installer" do CMake (OutputDir nao foi definido)
#endif

#define AppName "lncomm"
#define AppExe "bin\lncomm-client.exe"

[Setup]
; Identifica o programa nas atualizacoes e na desinstalacao: nunca altere.
AppId={{7C1D5B0E-3F64-4B0B-9A57-52E8C6D1F0A3}
AppName={#AppName}
AppVersion={#AppVersion}
VersionInfoVersion={#AppVersion}
UninstallDisplayName={#AppName}
UninstallDisplayIcon={app}\{#AppExe}

DefaultDirName={autopf}\{#AppName}
DisableProgramGroupPage=yes

; Por padrao, instala para todos os usuarios. Quem nao for administrador pode
; escolher instalar so para si.
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=dialog

; O Qt 6 requer Windows de 64 bits, a partir do Windows 10 1809.
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763

; Criado em client/src/main.cpp. Com o cliente aberto, inclusive na bandeja, o
; instalador e o desinstalador pedem para encerra-lo antes de continuar.
AppMutex=lncomm-client-running
RestartApplications=no

SetupIconFile=..\resources\lncomm.ico
WizardStyle=modern
Compression=lzma2/max
SolidCompression=yes
OutputDir={#OutputDir}
OutputBaseFilename=lncomm-client-{#AppVersion}-setup

[Languages]
Name: "ptbr"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "startup"; Description: "Iniciar o {#AppName} ao entrar no Windows"; GroupDescription: "{cm:AutoStartProgramGroupDescription}"; Flags: unchecked

[Files]
; Executavel, bibliotecas e plugins, todos copiados para a pasta do programa.
; Nada e instalado nas pastas do Windows.
Source: "{#PackageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppExe}"; WorkingDir: "{app}\bin"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; WorkingDir: "{app}\bin"; Tasks: desktopicon

[Registry]
; HKA: todos os usuarios (HKLM) ou so o atual (HKCU), conforme a instalacao. A
; segunda linha remove a entrada se a opcao for desmarcada em uma atualizacao.
Root: HKA; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "{#AppName}"; ValueData: """{app}\{#AppExe}"""; Flags: uninsdeletevalue; Tasks: startup
Root: HKA; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: none; ValueName: "{#AppName}"; Flags: deletevalue; Tasks: not startup

[Run]
Filename: "{app}\{#AppExe}"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent
