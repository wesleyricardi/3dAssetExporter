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
