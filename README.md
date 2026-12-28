## AssetExporter Offline

Objetivo:
- preparar a nova base do exportador sem depender da engine legada completa
- separar loading legado e escrita `GLB|GLTF` em camadas distintas
- manter tudo offline dentro do repositorio

Arquitetura inicial:
1. `src/legacy_loader/`
   - futura biblioteca de loading legado
   - responsabilidade unica: carregar assets antigos para uma estrutura limpa em memoria
2. `src/LoadedScene.h`
   - estrutura intermediaria neutra
3. `src/writer/`
   - writer `GLB|GLTF` baseado em `syoyo/tinygltf`
4. `dependencies/third_party/tinygltf/`
   - diretório padrão para uma cópia local do tinygltf (dependência externa)

Estado atual:
- o projeto compila sem linkar `smLib3d`, Direct3D ou stubs da engine antiga
- `tinygltf` ja esta integrado localmente
- o exporter ja grava `GLB|GLTF` com geometria de stage, UV, materiais basicos e texturas embutidas
- npc, monstros, `INX`, bones e animacoes ja foram portados
- **player exportado**: INX de player (95268 bytes / smMODELINFO completo) carrega automaticamente corpo + cabeca numa unica cena GLB

Smoke test:
```bat
build\AssetExporter\DebugClient\AssetExporter.exe --write-empty-scene "C:\temp\bootstrap.glb"
```

Exemplo de uso:
```bat
REM Stage
AssetExporter.exe --input "C:\projetos\Priston Tale\CronosTale\client\Field\SeaA\SeaA.smd" --output "C:\projetos\Priston Tale\CronosTale\exports\SeaA-offline.glb"

REM Player (corpo + cabeca automatico via szSubModelFile no INX de 95268 bytes)
AssetExporter.exe --input "C:\...\char\tmABCD\A001.inx" --output "C:\exports\fighter_armor01.glb"

REM Player com cabeca manual (override ou quando input e SMD direto)
AssetExporter.exe --input "C:\...\tmbA14_p.smd" --bones "C:\...\M1Bip.smb" --sub-model "C:\...\tmh-a01.smd" --output "C:\exports\mech_body_head.glb"
```

Composicao do player em GLB:
- `mesh[0]` = corpo (body) — armadura atual
- `mesh[1]` = cabeca (head/face) — cabelo atual
- skeleton e animacoes compartilhados (skin unico, mesmo INX)
- para trocar armadura: exportar INX da nova armadura (mesh[0] diferente, mesh[1] igual)
- para trocar cabeca: exportar INF de cabelo diferente como `--sub-model`

Convencao de nomes (para rastreabilidade):
| Prefixo       | Significado                                   |
|---------------|-----------------------------------------------|
| `t`/`M`       | Tempskron / Morion                            |
| `m`/`f`       | male / female                                 |
| `b`/`h`       | body / head                                   |
| `A..F`/`mA..` | classe (Mechanician, Fighter, Pikeman, etc.)  |
| numero        | ID da armadura ou variante de cabelo          |

### Testar um personagem equipado

Execute no PowerShell a partir da pasta que contém `client` e `AssetExporter`.
Este exemplo cria um Fighter com armadura, cabeça, machado e escudo.

```powershell
$exe = ".\AssetExporter\build\AssetExporter\Release\AssetExporter.exe"
$items = "client\image\Sinimage\Items\DropItem"
& $exe --input client\char\tmABCD\B022.inx --head Tmh-b04d.inx --weapon WA114 --shield DS123 --clips 38,17,27,50,52 --output Fighter.glb
```

O GLB contém um esqueleto compartilhado por corpo e cabeça. Cada item é um
nó rígido filho de uma articulação. Para trocar o item na engine, substitua
esse nó pelo GLB avulso com transformação local identidade. Preserve o pivô
e a escala na importação. O formato segue `smCHAR::SetTool`,
`smPAT3D::LinkParentObject` e `smPAT3D::SetFrame` do cliente.

| Opção | Referência ou articulação padrão |
|---|---|
| `--head` | INX, INF ou SMD. Nome simples é relativo à pasta do corpo |
| `--weapon` | `Bip weapon01` |
| `--shield` | `Bip01 L Forearm` |
| `--offhand` | Substitui o escudo. Usa `Bip01 L Hand`, `Bip weapon05` para WD ou o antebraço para DS |
| `--weapon WV101 --offhand WV101` | Par de modelos itWV101 e LitWV101 nos antebraços |
| `--weapon-bone`, `--offhand-bone` | Sobrescrevem a articulação de cada lado |

Use o identificador do modelo em DropItem, como `WA114`, o nome `itWA114.smd`
ou o caminho do SMD. Para outra pasta, informe `--item-dir`. A montagem
aceita combinações livres para testes e não verifica as restrições de classe
ou de uso com duas mãos. O item fica preso ao mesmo osso durante todo o clipe.
Trocas para as costas, efeitos e regras de combate ficam a cargo da engine.

`--clips` recebe índices de `extras.inxEntry` separados por vírgulas na ordem
de reprodução desejada. Em M1, o exemplo seleciona postura, caminhada,
corrida e dois ataques. Os índices variam conforme o INX. Omita a opção
para incluir todos ou use `--no-animation` para manter só a pose inicial.
O modo `--player` continua gerando peças e animações separadas.

### Itens avulsos e em lote

```powershell
& $exe --item WA114 --item-dir $items --output machado.glb
& $exe --items --input-path $items --output-path machados --prefix itWA
& $exe --items --input-path $items --output-path itens
```

O lote grava um GLB por SMD com o mesmo nome-base. A geometria usa as
coordenadas locais de encaixe do objeto. O filtro por prefixo ignora
maiúsculas e minúsculas. Se um item falhar, o lote continua e devolve
código diferente de zero ao final.

### Iluminação de personagens, itens e objetos

| Opção | Resultado |
|---|---|
| `--normals legacy` | Padrão. Recalcula uma média de normais das faces visíveis por vértice original, seguindo o princípio de SetGNormals |
| `--normals flat` | Uma normal por triângulo, como nas versões anteriores |
| `--normals smooth --smooth-angle 100` | Média ponderada pelo ângulo de cada canto. Aceita 0 a 180 graus entre faces. Também aceita `modern` |

Os modos funcionam com personagem montado, peças de `--player`, itens e objetos
rígidos de mapa. Preserve as normais importadas na engine. A opção não afeta
o terreno, a colisão, os pesos de animação ou a silhueta. O cálculo usa o
índice original dentro de cada objeto, inclusive nas costuras de UV. A média
legada é normalizada para glTF e pode divergir do original por quantização
e exclusão de triângulos ocultos. Para armas angulosas, experimente 35 graus.

### Objetos animados dos mapas

Exemplo a partir da pasta que contém o cliente e o projeto.

```powershell
$exe = ".\AssetExporter\build\AssetExporter\Release\AssetExporter.exe"
& $exe --input client\Field\ricarten\village-2.smd --stage-objects AssetExporter\maps\ricarten.txt --output Ricarten.glb --collision-output colisao.glb
& $exe --stage-object --input client\Field\ricarten\v-ani02.smd --output objeto.glb
```

A lista contém um caminho SMD por linha, relativo ao diretório do mapa.
Linhas iniciadas por # são comentários. A lista de Ricarten segue os 14
registros AddStageObject de field.cpp sem o evento WORLDCUP_FIELD.
Cada objeto tem seus pivôs e coordenadas de mapa. Ao importar o arquivo
completo, inicie todos os clipes em paralelo com repetição independente
(`animation.extras.loop`). Alguns visualizadores iniciam só o primeiro.
O relógio usa 2.000 ticks por segundo como smSTAGE_OBJECT::Draw. O GLB
repete a partir de zero, sem o ajuste de retorno de 160 ticks do cliente.

O modo cobre SMD rígido com chaves próprias de posição, rotação e escala.
Objetos com esqueleto externo, eventos e texturas animadas precisam de
tratamento separado. A colisão inclui só as faces físicas do terreno.
Fumaça, faíscas e efeitos disparados por horário, proximidade ou ações
precisam de emissores e regras na engine. Um efeito feito com uma malha
animada pode já aparecer entre os objetos. Não duplique o efeito.

### Compilação

No Developer PowerShell com MSVC v143, Windows SDK e MSBuild, execute a partir
do clone. Aponte para o diretório do [tinygltf](https://github.com/syoyo/tinygltf)
que contém `tiny_gltf.cc`, `tiny_gltf.h`, `json.hpp` e os dois headers de stb.

```powershell
$dep = (Resolve-Path ../source/dependencies/third_party/tinygltf).Path
msbuild AssetExporter.vcxproj /m /p:Configuration=Release /p:Platform=Win32 "/p:TinyGltfDir=$dep"
build/AssetExporter/Release/AssetExporter.exe --write-empty-scene build/test.glb
```

Se a biblioteca estiver em `dependencies/third_party/tinygltf` na raiz da solução,
omita o parâmetro `TinyGltfDir`. Substitua `Release` por `DebugClient` para depuração.

Se o MSBuild procurar um diretório inexistente de targets do Visual C++, aponte
`/p:VCTargetsPath` para o diretório instalado que contém `Microsoft.Cpp.Default.props`.
Inclua a barra final, por exemplo `"/p:VCTargetsPath=$targets/"` para v170.

### Colisão de mapas

Use `--collision-output mapa-col.glb` para exportar as faces com o bit
`SMMAT_STAT_CHECK_FACE`, inclusive pisos visíveis. Para manter o comportamento
antigo de exportar apenas paredes invisíveis, acrescente `--collision-walls-only`.
O filtro de material visual não limita a malha de colisão.

### Visibilidade de modelos

O carregamento de INX exclui objetos exclusivos dos níveis de detalhe secundários.
Use `--all-lods` para inspecionar todos os níveis juntos. Um SMD avulso não
possui a seleção de grupos do INX. Objetos compartilhados são mantidos.
`--include-hidden` inclui faces de materiais sem referências estáticas nem
animadas. Ambas as opções funcionam também em `--player`.

O lote de cabeças usa o INX quando há um INF com o mesmo nome. Quando
só existe o INF, o exportador lê as referências de modelo, níveis de
detalhe e movimentos do formato de cabeça em coreano (CP949) do cliente.
Por exemplo, `--class 3 --only-head Tmh-C01c.inf` usa o modelo TmhC01c
e o esqueleto M4.

### Eventos de animação

Cada animação recortada pelo INX inclui `extras.inxEntry` (índice original),
`extras.loop` e `extras.eventSeconds`. O vetor preserva as quatro posições de
evento. Zero significa posição vazia. Os tempos em segundos são relativos ao
início do clipe. Cabe ao jogo ler os eventos e controlar a repetição.

Quando o INX define uma lista de itens, `extras.itemIndices` guarda os
índices na tabela `sItem` do cliente. O valor `-1` indica desarmado. Esses
índices dependem da versão da tabela e são distintos dos códigos de modelo
como `WA114`. Os primeiros quatro aparecem em hexadecimal no nome do clipe.
O leitor infere por arquivo se os 104 bytes guardam 52 índices de 16 bits
ou 104 de 8 bits. Em caso de ambiguidade, usa a leitura legada de 8 bits.

### Iluminação de mapas

O exportador conserva o segundo mapa estático multiplicativo com nome contendo
`LightingMap` ou `LightMap`. Os campos `material.extras.lightmapTexture`
(índice em `textures`) e `lightmapTexCoord` (1) apontam para a textura RGB e
`TEXCOORD_1`. Para reproduzir por fragmento, leia as duas texturas como sRGB,
multiplique as cores em espaço linear e preserve o alfa da base. Desative
`COLOR_0` nesse material para evitar multiplicar duas vezes.

Visualizadores glTF genéricos usam `COLOR_0` como aproximação por vértice.
Isso preserva a iluminação ampla, mas pode perder detalhes dentro de triângulos
grandes. Essa implementação não simula animação de UV nem operações aditivas.

### Animações modulares

O modo `--player` usa o vínculo `szLinkFile` do INX selecionado ou da
armadura 001 da classe para localizar o INX de movimentos e seu esqueleto.
Knight usa `M1Bip.inx` e Atalanta usa `M2Bip.inx`. Sem um vínculo válido,
o exportador tenta localizar o esqueleto pelo nome. A opção `--bones`
tem prioridade. A exportação direta com `--input` também segue o vínculo
quando o INX não indica um arquivo de movimento próprio.

Quando o SMB principal contém todos os segmentos do INX, o modo `--player`
gera `skeleton/base.glb` e `skeleton/weapon/armed_NN.glb` a partir dele.
A numeração acompanha os segmentos extras em ordem crescente de MotionFrame.
Ela não corresponde necessariamente ao sufixo de um arquivo avulso de arma.

## Pacotes de mapas

A partir da raiz que contém `AssetExporter`, `source` e `client`, com Python 3.10+ e o executável Release, rode no PowerShell

```powershell
$exe = "AssetExporter/build/AssetExporter/Release/AssetExporter.exe"
python AssetExporter/tools/export_map.py --list
python AssetExporter/tools/export_map.py --exe $exe --map 3 --output exports/teste-ricarten
python AssetExporter/tools/export_map.py --exe $exe --all --output exports/teste-mapas
python AssetExporter/tests/check_map_package.py exports/teste-mapas
```

Use uma pasta de saída nova. Se o script estiver ao lado de `AssetExporter.exe`, pode omitir `--exe`. Use `--client` e `--source` para alterar as pastas padrão `client` e `source/src/master`. A leitura de `field.cpp` considera o perfil Brasil com Moryon e sem World Cup. Ela reconhece as chamadas usadas nesse código. Outras variantes do pré-processador e expressões C++ exigem revisão.

O lote cria uma pasta por código de campo e registra falhas e avisos em `report.json`. O código de saída fica diferente de zero se algum mapa falhar. Um aviso pode indicar objeto ausente, nível não resolvido ou efeito dependente do cliente. Revise os avisos antes de integrar.

### Como carregar na engine

1. Leia `map.json`. Instancie `terrain.glb` e os GLBs listados em `objects` na origem, mantendo suas transformações internas. Use `collision.glb` só na física. As coordenadas dos JSONs já estão no espaço do glTF, com Y para cima e Z invertido em relação ao cliente. Os objetos animados incluem peças rígidas e modelos com esqueleto SMB. Reproduza seus clipes em loop.
2. Para o terreno, reproduza `UV_scroll` onde houver suporte a `KHR_animation_pointer` e `KHR_texture_transform`. Em outros casos, o shader pode ler `materials.json` e somar a U o valor `(floor(ms / stepMs) % periodSteps) * uPerStep`. Não aplique o movimento duas vezes. As camadas secundárias precisam de shader próprio com `TEXCOORD_1` e a operação legada. Ignore texturas com índice -1. Os PNGs de `textures/` correspondem a imagens do terreno. Cada objeto traz suas texturas embutidas.
3. Aplique `lights.json` com posição, alcance e RGB legado. A máscara de bits inclui noite (1), lente (2), pulsação (4) e dinâmica (524288). Calibre a intensidade na engine. `environment.json` contém o centro, pontos iniciais, códigos de céu, música e horários. Os códigos são referências, sem trilha musical ou céu embutido.
4. Use `portals.json` para conexões e destinos. `effects.json` distingue seleção de destino, efeito de retorno e vaga-lumes. Na floresta, durante a noite, teste se os bits indicados por `counterMask` no contador e por `timeMsMask` no relógio estão ambos zerados. Sorteie cada eixo com `(randomInt(0, randomModulus - 1) + offset) * scale` relativo ao jogador. Os PNGs e a sequência vêm dos recursos do cliente. Os tempos e modos de mistura seguem os valores originais. A trajetória e a simulação das partículas ainda precisam ser implementadas pela engine.
5. Em `audio.json`, use as faixas ambientes de dia e noite e os emissores posicionais. Os WAVs referenciados ficam em `audio/`. O pacote inclui apenas recursos locais. Mantenha as saídas fora do repositório.
