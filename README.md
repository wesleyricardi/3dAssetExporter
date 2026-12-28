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
   - snapshot vendorizado da biblioteca e dependencias minimas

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

Compilacao:
```bat
cmd /c scripts\vscode-msbuild.cmd Build DebugClient
```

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
