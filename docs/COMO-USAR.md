# Input Manager LE: como usar

Para Skyrim Legendary Edition (1.9.32), SKSE 1.7.3.

## 1. O que é, em poucas linhas

O **Input Manager** não faz nada de visível por si só. É uma **camada de entradas partilhada**: define **ações** com nome
(por exemplo "Mouse Mode" ou "Esquiva"), diz **que tecla ou botão** as dispara, e **avisa os mods** que estão à escuta dessa ação.

Pensa assim: os mods dizem "quero uma ação chamada X"; **tu escolhes a tecla** numa página única; o Input Manager avisa o mod
quando a carregas. Assim as teclas de todos os mods ficam num só sítio e deixam de chocar umas com as outras.

O pacote traz quatro coisas:

| Peça | Para que serve | Precisas de gamepad? |
|---|---|---|
| **Página no KHA OS** | Criar ações e escolher as teclas | Não |
| **Mouse Mode** | Usar o comando como rato | Sim |
| **Monitor de teclas no ecrã** | Mostra o teclado e o rato no ecrã | Não |
| **Rato único e bloqueio no KHA OS** | Um só cursor, e o jogo não reage ao KHA OS | Não |

**Importante:** uma ação sozinha não faz nada no jogo. Só tem efeito quando **outro mod** (um plugin nativo que use a API do Input Manager)
a escuta. Para ver uma ação a disparar, liga `LogEvents=1` em `Settings.ini` e olha para o `InputManager.log` (passo 4).

## 2. Instalar

Instala `InputManagerLE` como um mod normal (a pasta tem `SKSE/Plugins/...`). Precisas do **KHA OS** para ter a página.
Sem o KHA OS o resto funciona, mas as ações têm de ser editadas à mão em `Actions.ini`.

## 3. Abrir a página

Abre o hub do KHA OS (a tecla que o abre nas tuas definições do KHA OS) e escolhe **Input Manager LE**. Tem três abas:

- **Actions**: as ações e as suas teclas.
- **Settings**: tempos, bloqueios e monitor de teclas.
- **About**: contadores de estado.

Tudo o que mudas na página fica gravado logo.

## 4. Teste rápido de 2 minutos

1. Em **Actions**, escreve um nome (por exemplo `Teste`) e carrega em **Add action**.
2. À direita, em **Keyboard and mouse**, carrega no botão **Key** (diz *none*) e depois numa tecla, por exemplo **G**.
   O estado passa a **Press**.
3. Liga `LogEvents=1` em `SKSE/Plugins/InputManager/Settings.ini`, carrega na tecla **G** e abre o `InputManager.log`: aparece
   `event triggered: Teste` quando carregas e `released: Teste` quando largas.

Se isto funciona, o Input Manager está a ver as tuas teclas e os mods podem usá-las.

## 5. Os estados de uma ação

Cada tecla (ou botão) de uma ação tem um **estado**:

| Estado | Dispara quando... |
|---|---|
| **Press** | carregas na tecla (e avisa também quando largas) |
| **Hold** | manténs a tecla carregada durante o tempo de *hold* (0,5 s por defeito) |
| **Tap** | carregas e largas depressa. Com *taps* = 2 é duplo toque, 3 é triplo... |
| **Ignored** | a tecla não conta |

**Modificador:** além da tecla principal podes pedir um modificador, por exemplo `Shift + G`.
O modificador tem de estar carregado (em **Press**) ou carregado há tempo suficiente (em **Hold**) quando carregas na principal.

**Toque simples e duplo na mesma tecla:** se tens duas ações na mesma tecla, uma com 1 toque e outra com 2, a de 1 toque espera um instante
(a *tap window*) para ter a certeza de que não vem o segundo toque.

**Tempos:** em **Settings** mudas o tempo de *hold* e a janela de *tap* para todas as ações. Numa ação em particular marca
**Custom timings** para lhe dar tempos próprios.

**Conflitos:** a mesma combinação não pode estar em duas ações. A página recusa e diz qual é a outra.

**Teclado e gamepad são independentes:** a mesma ação pode ter uma tecla no teclado e um botão no comando.

**Apagar:** o botão *Delete this action* só funciona se no máximo um mod escutar a ação.

## 5b. O que uma ação faz sozinha (efeitos)

Em cada ação, a secção **When it fires** tem efeitos:

| Efeito | O que faz |
|---|---|
| **Toggle typing mode** | liga e desliga o modo de escrita |
| **Typing mode while held** | modo de escrita ligado enquanto manténs a tecla (ações Press ou Hold) |
| **Toggle key monitor** | liga e desliga o monitor de teclas |
| **Show a message** | mostra um texto no ecrã |

**Não precisas do modo de escrita para escrever na página do Input Manager.** A página recebe o texto diretamente do teclado.
O modo de escrita é para **outros** campos de texto do jogo (por exemplo, o nome da personagem na criação) quando tens mods com atalhos.
Para o testar: liga-o (ação com o efeito, ou o botão em Settings), abre um campo de texto do jogo e escreve; os atalhos dos outros mods não devem disparar.

**Automático:** em *Settings*, *Switch typing mode on by itself while a text field is selected* (ligado por defeito) liga o modo de escrita
sozinho enquanto um campo de texto está selecionado e desliga quando sais, sem avisos. É o que o mod Type Mode faz.

**Modo de escrita:** serve para escrever num campo de texto sem que os atalhos de **outros mods** disparem (por exemplo, escrever um nome e a
letra "i" abrir um menu de um mod). Enquanto está ligado, esses mods deixam de ver o teclado. O jogo continua a receber as teclas,
por isso o campo de texto funciona. Aparece **TYPING MODE** no ecrã. Para o usar, cria uma ação, dá-lhe o efeito
*Toggle typing mode* e escolhe a tecla (por exemplo F10).

## 5d. Teclado virtual (escrever com o rato ou com o comando)

Um teclado no ecrã para escrever nos campos de texto do jogo (nome da personagem, caixas de texto de mods...).

**Abrir:** cria uma ação, escolhe a tecla ou o botão que quiseres, e em *When it fires* põe o efeito **Toggle virtual keyboard**.
Também há um botão *Open the virtual keyboard now* em **Settings**. Primeiro abre o campo de texto no jogo e depois abre o teclado.

**Com o rato:** clica nas teclas. Backspace, setas, Delete e Espaço repetem se manténs o rato carregado.
**Com o comando:** D-pad ou stick esquerdo escolhem a tecla (a tecla escolhida tem contorno dourado) e:

| Botão | O que faz |
|---|---|
| **A** | escreve a tecla escolhida |
| **B** | Backspace |
| **X** | Espaço |
| **Y** | Shift (só para a próxima tecla) |
| **LB / RB** | mover o cursor do texto para a esquerda / direita |
| **LT** | Caps Lock |
| **RT** | Delete |
| **Start** | Enter |
| **Back** | fechar |

As letras mostradas seguem o **teu** layout de teclado (se tens `ç` ou acentos, aparecem).
Enquanto está aberto, o jogo não recebe o rato nem o comando, e os atalhos de outros mods ficam calados (aparece TYPING MODE).

**Abrir sozinho:** em **Settings**, *Open by itself when a text field is selected*: *Always* (por defeito), *Only while you use the gamepad*
ou *Never*. O jogo sabe quando um campo de texto está selecionado; nesse momento o teclado abre, e fecha quando saíres do campo.
Se o fechares à mão (Back), só volta a abrir no campo seguinte. O `InputManager.log` regista `MenuWatch: text input ON/off`.

**Como escreve:** em **Settings**, *How it types*. O padrão (*Characters sent to the window*) envia **caracteres**, como quando escreves de verdade;
Backspace, Enter, setas e Delete vão sempre como teclas. A opção *Keyboard keys* envia as letras como teclas, e o jogo pode lê-las como teclas
de menu (era o que fazia sair do campo de texto).

## 5c. Usar o comando em mods feitos para teclado

No comando há poucos botões, e muitos mods pedem uma tecla do teclado. O efeito **Send a keyboard key** resolve isto: quando uma ação dispara,
o jogo e os outros mods veem **essa tecla** como se a tivesses carregado. Assim, um combo do comando abre o menu de um mod só de teclado.

Exemplo (comando): cria a ação `Menu do mod X` e põe o botão **Y** em **Press**, com o modificador **LB** em **Hold**. Em *When it fires*
escolhe *Send a keyboard key*, carrega em *choose the key to send* e carrega na tecla que o mod pede (por exemplo **F5**). Modo **Short press**.
Agora, **LB + Y** faz o mesmo que carregar F5.

- **While held:** a tecla fica carregada enquanto manténs a ação (para mods que precisam de a manter). **Short press:** um toque curto.
- **Shift, Ctrl, Alt:** marca as caixas se o mod pede uma combinação (por exemplo Ctrl + F5).
- Uma ação de **Tap** (por exemplo duplo toque) envia sempre um toque curto.
- **Sequências:** junta vários efeitos *Send a keyboard key* na mesma ação, em *Short press*, e dá a cada um um **wait before (ms)**
  diferente: as teclas saem uma a seguir à outra (por exemplo F5, e 300 ms depois G).
- Nada é enviado enquanto o modo de escrita está ligado nem enquanto o KHA OS está aberto.
- O mod que recebe a tecla não precisa de saber de nada.

**Testar sem comando:** cria uma ação `Teste`, põe a tecla **F8** em **Press**, e o efeito *Send a keyboard key* com **Tab**, *Short press*.
No jogo, carrega em F8: deve abrir o inventário (ou o menu que o Tab abre). Com `LogEvents=1` em `Settings.ini` o `InputManager.log` regista o envio.

**Limite que ainda não sei:** o Skyrim pode ignorar o teclado quando está a usar o comando. Se uma tecla enviada funcionar com o teclado
mas não com o comando ligado, diz-me, porque é o primeiro ponto a resolver. Por agora só se enviam teclas do teclado (não botões do rato).

## 5e. Eventos Papyrus (para mods em script)

Sempre que uma ação dispara ou é largada, o Input Manager envia um **ModEvent** do SKSE, como o original:

- `InputManager_ActionTriggered` e `InputManager_ActionReleased`
- `strArg` = nome da ação, `numArg` = número (ID) da ação

Um script de um mod ouve assim:

```papyrus
Event OnInit()
    RegisterForModEvent("InputManager_ActionTriggered", "OnActionTriggered")
    RegisterForModEvent("InputManager_ActionReleased", "OnActionReleased")
EndEvent

Event OnActionTriggered(string eventName, string strArg, float numArg, Form sender)
    If strArg == "A Minha Acao"
        ; faz algo
    EndIf
EndEvent
```

**Como o jogador escolhe a tecla:** na página do Input Manager cria uma ação com **exatamente esse nome** (`A Minha Acao`) e escolhe a tecla ou o botão.
O script reage a essa ação. Pode desligar-se em *Settings* (*Send Papyrus mod events...*) ou `PapyrusEvents=0` em `Settings.ini`.
Durante o modo de escrita as ações ficam caladas, e os eventos também.

**Ainda não existe:** as funções Papyrus do original (`InputManager.CreateInput`, `UpdateListener`, ...). Quem as usa precisa de uma versão da página
onde o jogador cria a ação à mão, como acima.

## 6. Mouse Mode (precisa de comando)

Usa o comando como rato, por exemplo nos menus do jogo.

- **Ligar / desligar:** mantém **RB** carregado meio segundo. Ouves um aviso sonoro, diferente ao ligar e ao desligar.
- **Stick direito:** move o rato. **Stick esquerdo:** continua a ser o do jogo.
- **LT** = clique esquerdo, **RT** = clique direito, **clique no stick direito** = clique do meio.
- **Cima / baixo do D-pad:** scroll.
- **A** = confirmar, **B** = cancelar.
- **Back** sai sempre do modo.

A tecla que liga o modo é a ação **Mouse Mode** na página: muda-a lá como qualquer outra.
Os restantes botões mudam-se em `SKSE/Plugins/MouseMode/Settings.ini`: cada botão é um número, que é **266 + o valor do botão do XInput**:

| Botão | Código | Botão | Código |
|---|---|---|---|
| D-pad cima | 267 | A | 4362 |
| D-pad baixo | 268 | B | 8458 |
| D-pad esquerda | 270 | X | 16650 |
| D-pad direita | 274 | Y | 33034 |
| Start | 282 | LB | 522 |
| Back | 298 | RB | 778 |
| Clique stick esq. | 330 | **LT** | 275 |
| Clique stick dir. | 394 | **RT** | 276 |

Também há `MouseSpeed` (velocidade), `Deadzone`, `MouseJoystick` e `DirectionJoystick` (0 = esquerdo, 1 = direito) e `FeedbackBeep` (0 = sem som).

**A e B** só funcionam como confirmar / cancelar **dentro de menus** (como no original). Fora de menus não fazem nada enquanto o modo está ligado.
Se isto te atrapalhar, põe `ConfirmOnlyInMenus=0` em `MouseMode/Settings.ini`.

## 7. Monitor de teclas no ecrã

Em **Settings**, secção do monitor, liga **Show the keyboard / mouse monitor while playing**. Desenha um teclado e um rato no canto do ecrã,
e as teclas acendem quando as carregas. Não depende do KHA OS nem bloqueia o jogo.

- Canto, tamanho e opacidade: nos controlos da mesma secção.
- **Sempre visível:** desmarca para só aparecer enquanto carregas em algo.
- **Que teclas mostrar:** são seis linhas de texto. Cada tecla é `código:nome:largura`, e o número antes do `;` desloca a linha:

  ```
  Row2=0;15:TAB:1.4,16:Q,17:W,18:E
  ```

  O **código** de qualquer tecla aparece em **Settings**, na linha *Last key you pressed*, quando a carregas. O nome e a largura são opcionais.
  O rato é `256` (esquerdo), `257` (direito), `258` (meio), `259` e `260` (laterais).
- **Reset key layout** volta à disposição por defeito.
- **Esconder nos menus:** marca *Hide the keyboard / mouse while a game menu is open* e o teclado e o rato deixam de aparecer quando há um menu
  do jogo aberto (inventário, mapa, diálogo...). Os avisos e o letreiro TYPING MODE continuam a aparecer. A página mostra os menus abertos nesse
  momento. Só os menus que estão na lista **Menus that hide it** escondem o monitor (inventário, mapa, diário, diálogo... e o *Cursor Menu*, que só
  existe com um menu aberto). Os mods deixam menus sempre abertos, por isso a lista diz o que conta, e não o que ignorar. Se um menu de um mod
  devia esconder o monitor, acrescenta o nome dele (aparece em *Open game menus right now* e no log). O `InputManager.log` regista os menus abertos (`MenuWatch: open menus [...]`).

## 8. Cursor único e bloqueio no KHA OS

Com o KHA OS aberto:

- aparece **um só cursor** (o do Windows) e, ao fechar, ele volta a esconder-se;
- o jogo **deixa de receber** o rato, as teclas de navegação (W A S D e setas), as de confirmar (E, Espaço, Enter) e, no comando,
  D-pad, stick esquerdo e A. O KHA OS continua a receber tudo.

Cada bloqueio liga-se ou desliga-se em **Settings**. As teclas bloqueadas são listas de códigos que podes editar.
Se algo correr mal, desliga **One cursor** para desligar tudo isto.

## 9. Onde ficam os ficheiros

```
SKSE/Plugins/InputManager/Actions.ini      as ações e as suas teclas
SKSE/Plugins/InputManager/Settings.ini     tempos, bloqueios e monitor
SKSE/Plugins/InputManager/InputManager.log registo (envia-o se houver problemas)
SKSE/Plugins/MouseMode/Settings.ini        botões do Mouse Mode
SKSE/Plugins/MouseMode/MouseMode.log
```

## 10. Para quem faz mods (plugins nativos)

Um plugin SKSE em C++ usa o Input Manager assim (cabeçalho `src/InputManagerAPI.h`, sem dependências):

```cpp
#include "InputManagerAPI.h"
namespace IM = InputManagerAPI;

void OnAction(int kind, int id, const char* name) {   // kind 0 = disparou, 1 = largou
    if (id == g_myAction && kind == 0) { /* faz algo */ }
}

// depois de o Input Manager estar carregado:
if (IM::RequestAPIDirectV2()) {
    g_myAction = IM::_API->CreateInput(0, "A Minha Acao");           // 0 = ação
    IM::_API->UpdateListener(0, g_myAction, "O Meu Mod", "Para que serve", true);
    IM::RegisterEventCallback(OnAction);
}
```

O jogador escolhe a tecla na página; o teu plugin só recebe o evento.

## 11. O que ainda não existe

- **Eventos Papyrus** (`InputManager_ActionTriggered`): mods em script não recebem as ações. Os mods da versão SE que dependem
  disso não funcionam na LE sem esse passo.
- **Gestos e motions** (combinações de movimento do stick ou sequências de teclas).
- Página própria do Mouse Mode no KHA OS.

## 12. Se algo correr mal

**O monitor não aparece?** No `InputManager.log` procura as linhas `D3DHud:`. Boas notícias: `first EndScene call reached the hook` e
`first frame drawn`. Se o log mostrar `EndScene calls=0`, abre a página do Input Manager no KHA OS uma vez: o mod usa o dispositivo
que o KHA OS lhe entrega e liga-se a ele (aparece `hooking the device KHA OS drew on`). Envia o log em qualquer caso.

**Dois cursores?** Procura `CursorFix:` no log. `game window ... subclassed` e `hub closed, cursor restored` são o normal.

1. Fecha o jogo e abre `InputManager.log` (e `MouseMode.log`).
2. Procura linhas com `ERROR` ou `could not`.
3. Envia o log, as `.ini` e uma descrição do que fizeste.
