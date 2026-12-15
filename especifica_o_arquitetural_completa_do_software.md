# Yarigai — Especificação Arquitetural Completa: Estúdio de Arte e Animação 2D (Fluxo Japonês)

> **Produto:** **Yarigai** · **Desenvolvido e proprietário do:** **Estúdio Inkspoty**  
> *Todo o software, binários, documentação e formatos de arquivo pertencem ao Estúdio Inkspoty — ver §1.2.*

**Versão:** 1.3 (Blueprint Técnico) — *1.1: identidade do produto (Yarigai by Inkspoty, §1.2) e política de complementos em Rust (§1.3) explicitadas. 1.2: **eixo temporal vertical obrigatório** — a Timeline do produto é a *X-Sheet* vertical em todos os painéis e workspaces (§3.3.A, §3.4.D). 1.3: **Estágio 2b-1** (viewport `QRhiWidget`/Vulkan com espelho corrigido) e **Estágio 1b** — anexo `melhorias_e_otimiza_es_da_brush_engine.md` incorporado como roteiro da brush engine (afine de entrada, pós-correction RDP, entrada sem compressão).*  
**Stack Principal:** C11 (Core & Kernels), C++20 (Application Model & UI), Qt 6 (`QtWidgets` + `QRhi`), Intrínsecas SIMD (`AVX2` / `NEON`), FFmpeg (`libavformat`, `libavcodec`, `libswresample`), LZ4/Zstd, CMake + Ninja. Rust apenas como complemento pontual (§1.3).

---

## 1. Filosofia e Princípios Fundamentais de Engenharia

Este documento estabelece a arquitetura completa de um software desktop de nível profissional voltado para **ilustração digital e animação 2D tradicional no fluxo de estúdio japonês** (*Sakuga*, *Genga*, *Douga*, *Shiage* e *Satsuei*).

O projeto foi concebido para resolver os gargalos clássicos de ferramentas gráficas — latência de entrada da mesa digitalizadora, consumo explosivo de memória RAM/VRAM em cenas longas, perda de qualidade em movimentos de câmera e acoplamento rígido entre interface gráfica e lógica de renderização.

### 1.1. Os Cinco Pilares Arquiteturais

1. **Separação Estrita em Camadas Unidirecionais:**
   * A dependência flui exclusivamente de cima para baixo (`ui_qt6` $\rightarrow$ `app_model` $\rightarrow$ `brush_engine` / `core`).
   * Nenhuma biblioteca ou tipo do Qt (`QImage`, `QPointF`, `QColor`, `QString`) pode ser incluído nos módulos `core/`, `brush_engine/` ou `app_model/`. Isso permite compilar o motor em modo *headless* (CLI) para renderização em servidores ou *render farms* e garante longevidade ao código.
2. **Núcleo Imutável com ABI Estável (`core/` em C11 Puro):**
   * Escrito em C11 estrito, evitando *name mangling*, exceções ou RTTI nas estruturas fundamentais de memória de pixels e formato de arquivo. Uma vez estabilizado, o `core/` raramente sofre alterações, garantindo que projetos salvos na versão 1.0 abram perfeitamente décadas depois.
3. **Engine de Brush Proprietária "Zero-Dependency" (`brush_engine/`):**
   * Desenvolvida internamente sem dependências de motores gráficos de terceiros (sem Skia, Cairo ou OpenCV). Comunica-se com o restante do sistema exclusivamente por meio de ponteiros opacos e um *callback* de acesso à memória (`TileAccessCallback`).
4. **Desenho (*Cel*) $\neq$ Exposição (*Frame*):**
   * O banco de ativos visuais (*Cel Bank*) armazena cada desenho uma única vez na memória. A ***X-Sheet* vertical** (linha do tempo do produto — §3.4.D) armazena apenas referências lógicas (IDs) apontando para esses desenhos, permitindo repetição *on twos*, *on threes*, ciclos de caminhada e edição não-destrutiva sem duplicação de RAM.
5. **Zero Alocação no *Hot Path* de Pintura:**
   * Durante o movimento contínuo da caneta (`stroke_update`), nenhuma alocação dinâmica (`malloc`, `calloc`, `new`, `std::vector::push_back` com realocação) é permitida. Todos os buffers intermediários de curvas, *dabs* e mistura de pixels operam sobre *scratchpads* pré-alocados por *thread*.

### 1.2. Identidade do Produto e Créditos Obrigatórios (Inkspoty)

**Nome oficial do produto:** **Yarigai** — *software proprietário de ilustração e animação 2D desenvolvido pelo **Estúdio Inkspoty***. Todo o software, seus binários, documentação e formatos de arquivo são propriedade do Estúdio Inkspoty.

O crédito ao estúdio é **obrigatório e explícito** em todos os pontos de contato:

| Ponto | Texto Obrigatório |
| :--- | :--- |
| Título da janela principal | `Yarigai — Estúdio Inkspoty` |
| Diálogo *Sobre / About* | `Yarigai — Desenvolvido pelo Estúdio Inkspoty` + versão + `© Inkspoty. Todos os direitos reservados.` |
| *Splash screen* | Logo do Inkspoty + `Yarigai by Inkspoty` |
| Cabeçalho de todo arquivo-fonte | `Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty.` |
| `README.md` e `LICENSE` | Identificação clara do Inkspoty como autor e proprietário |
| Export `.jsx` (After Effects) | Comentário de crédito no topo do script gerado |
| Metadados do arquivo `.kyoga` / `.ikigai` | Campo de estúdio/autoria gravado no cabeçalho do projeto |

Nenhum build pode remover ou substituir a identificação do Inkspoty sem autorização expressa do estúdio.

### 1.3. Política de Complementos em Rust

A arquitetura principal permanece **C11 (`core/`, `brush_engine/`) + C++20 (`app_model/`, `ui_qt6/`)** conforme descrito neste documento — o ABI estável do `core/` e o *hot path* de pintura não são afetados por Rust.

Rust pode ser utilizado **apenas como complemento pontual**, onde agregar valor sem quebrar as camadas:

* Ferramentas CLI de suporte (validação/migração de formatos, inspeção de tiles, geradores de dados de teste).
* Testes de propriedade e *fuzzing* do formato `.kyoga` / `.ikigai`.
* Bibliotecas expostas ao resto do sistema exclusivamente via **FFI C** (ponteiros opacos), como camada alternativa de compressão (LZ4/Zstd/XXH3) se desejado.

Regras: (a) nunca dentro do *hot path* de pintura; (b) nunca expor tipos Rust no ABI público do `core/`; (c) Rust é opcional — se não houver ganho claro, mantém-se a solução C/C++.

---

## 2. Diagrama Geral da Arquitetura e Fluxo de Dados

```text
====================================================================================
 CAMADA 4: UI & WORKSPACE (ui_qt6/) — C++20 + Qt 6 (QtWidgets / QRhiWidget)
------------------------------------------------------------------------------------
 [Input Thread / QTabletEvent]       [Workspace: Sakuga]      [Workspace: Satsuei]
  └─> Lock-Free SPSC Ring Buffer      ├─> X-Sheet Vertical     ├─> Field Chart HUD
                                      ├─> Light Table UI       ├─> Graph Editor (eixo t vertical)
 [Viewport GPU: QRhiWidget]           └─> Brush/Color Docks    └─> X-Sheet Vertical (Keyframes)
  └─> Upload parcial (Dirty Rects) -> Shaders de Composição + Multiplane + Overlays
====================================================================================
                 │ (Consome eventos)              ▲ (Notifica Dirty Tiles / Signals)
                 ▼                                │
====================================================================================
 CAMADA 3: APPLICATION & DOCUMENT MODEL (app_model/) — C++20 (STL Pura)
------------------------------------------------------------------------------------
 [Document & X-Sheet Engine]         [Camera 2.5D Rig]        [Audio & Export Engine]
  ├─> Cel Bank (DrawingAssets)        ├─> Peg Hierarchy        ├─> FFmpeg PCM (48kHz)
  ├─> Exposure Grid (Frames)          ├─> Paralaxe Z           ├─> Waveform MIP-maps
  ├─> UndoStack (CoW Tile Diffs)      ├─> Newton-Raphson       ├─> Headless Render Pool
  └─> Light Table Resolver            └─> Field Metrics        └─> ProRes/PNG/EXR/.jsx
====================================================================================
                 │ (Envia StrokePoints)           │ (Gerencia Ciclo de Vida)
                 ▼                                ▼
====================================================================================
 CAMADA 2: BRUSH ENGINE (brush_engine/)    CAMADA 1: CORE / FOUNDATION (core/)
 Proprietária — C11 / C++20 + SIMD         Imutável — C11 Puro (ABI Estável)
----------------------------------------  ------------------------------------------
 ├─> Real-time Stabilizer (String Pull)    ├─> Sparse Tile Grid (128x128 RGBA16)
 ├─> Post-Correction & Tapering            ├─> Memory Pool & Arena Allocators
 ├─> Centripetal Catmull-Rom Spline        ├─> Atomic Ref-Counting (Copy-on-Write)
 ├─> 16-bit Pixel & Pigment Blender        ├─> Telemetria de Vazamento (active_tiles)
 ├─> Studio Binarizer (Hard Threshold)     └─> Serialização Binária Versionada (LZ4)
 └─> AVX2 / NEON Vector Kernels
                 │                                ▲
                 └────── TileAccessCallback ──────┘
                        (Contrato C Puro de Escrita)
====================================================================================
```

---

## 3. Especificação Detalhada das Camadas

### 3.1. Camada 1: Núcleo Imutável (`core/`) — C11 Puro

O módulo `core/` é o alicerce de dados do aplicativo. Ele trata imagens não como matrizes lineares gigantes, mas como **grades esparsas de blocos (Tiles)**.

#### A. Formato Interno de Pixel (`RGBA16`)
* Todos os buffers de trabalho operam em **16 bits inteiros sem sinal por canal** (`uint16_t`, intervalo `0` a `65535`), totalizando **8 bytes por pixel**.
* **Justificativa:** Operar em 8 bits (`0–255`) introduz *banding* (degraus visíveis) e erros de arredondamento acumulado quando pincéis de baixa opacidade (ex: 3% a 10% em aquarela ou lápis *genga*) são sobrepostos dezenas de vezes. Em 16 bits, a precisão cromática é preservada durante todo o pipeline até a exportação final.
* **Premultiplied vs. Straight Alpha:** Internamente, os *tiles* armazenam **Premultiplied Alpha** para acelerar operações de composição e mistura SIMD; na exportação de sequências PNG/TGA/EXR, o compositor converte para *Straight Alpha* (ou mantém conforme configuração do estúdio) para evitar halos escuros em softwares externos como o *After Effects*.

#### B. Sistema de Tiles Esparsos e Arena Allocator
* **Dimensão do Tile:** `128 × 128` pixels.
  * Tamanho em memória por tile: $128 \times 128 \times 8\text{ bytes} = 131.072\text{ bytes}$ (**128 KB** exatos, alinhados em fronteira de 64 bytes para leitura direta por registradores AVX2/AVX-512).
* **Alocação Esparsa:** Um canvas de `8000 × 4500` pixels com apenas um personagem desenhado no centro não aloca $288\text{ MB}$ por camada — ele aloca apenas os ~40 *tiles* que contêm tinta (~5 MB). Regiões transparentes são representadas por ponteiros `NULL` na tabela de hash/grade da camada.
* **Tile Pool e Arenas:** Em vez de chamar `malloc()` e `free()` milhares de vezes durante a pintura (o que fragmenta a heap do sistema operacional), o `core/` mantém um `TilePool` pré-alocado em blocos contínuos (*Arenas*). Quando um *tile* deixa de ser usado, ele retorna instantaneamente para uma *free-list* lock-free.

#### C. Copy-on-Write (CoW) e Contagem de Referência Atômica
Cada estrutura `CoreTile` possui um cabeçalho de controle:

```c
typedef struct CoreTile {
    atomic_uint_fast32_t ref_count; // Contagem de camadas/estados de Undo usando este tile
    uint32_t flags;                 // Dirty flags, estado de compressão, canal travado
    int32_t tile_x;                 // Coordenada X na grade do canvas
    int32_t tile_y;                 // Coordenada Y na grade do canvas
    uint16_t* pixels;               // Ponteiro alinhado (64-byte) para 128x128x4 uint16_t
} CoreTile;
```

* Quando o usuário duplica um quadro ou avança na *X-Sheet*, nenhuma memória de pixel é copiada: apenas os ponteiros dos `CoreTile` são copiados e seus `ref_count` são incrementados atomicamente.
* Quando a *Brush Engine* solicita escrita em `(tile_x, tile_y)`:
  1. Se o ponteiro for `NULL`, um novo `CoreTile` zerado é retirado do `TilePool` (`ref_count = 1`).
  2. Se `ref_count > 1`, o `core/` aloca um novo *tile*, copia os 128 KB do original (via `memcpy` vetorizado), decrementa o `ref_count` do antigo (que permanece intacto na pilha de *Undo*) e entrega o novo *tile* (`ref_count = 1`) para escrita.

#### D. Formato de Arquivo Proprietário (`.kyoga` / `.ikigai`)
O formato de salvamento foi projetado para abertura instantânea e retrocompatibilidade permanente:
* **Cabeçalho Fixo (64 bytes):** *Magic Number*, versão do formato, metadados do projeto (FPS, resolução da câmera, profundidade de bits) e ponteiros de *offset* para as tabelas de índice.
* **Deduplicação Global de Tiles:** Antes de gravar, cada `CoreTile` recebe um hash rápido (ex: `XXH3`). Se dois quadros compartilham o mesmo *tile*, ele é gravado no disco apenas uma vez.
* **Compressão Paralela:** Cada *tile* único é comprimido em paralelo por um pool de *threads* usando **LZ4** (para salvamento automático ultrarrápido sem engasgar o artista) ou **Zstd** (para arquivamento final compacto).

---

### 3.2. Camada 2: Engine de Brush Proprietária (`brush_engine/`) — C11 / C++20 + SIMD

A engine de pincéis é compilada como uma biblioteca estática ou dinâmica independente (`libbrush_engine`), blindada por uma API C pura (`brush_engine.h`).

#### A. Fronteira C Pura e Contrato de Memória
A engine não conhece janelas, camadas ou arquivos. Sua interface pública resume-se a criar um contexto de pincel, alimentar eventos de entrada e fornecer o *callback* de acesso aos *tiles*:

```c
typedef struct BrushEngine BrushEngine;
typedef struct BrushPreset BrushPreset;

typedef struct {
    float x;
    float y;
    float pressure;   // 0.0f a 1.0f
    float tilt_x;     // -1.0f a +1.0f
    float tilt_y;     // -1.0f a +1.0f
    float rotation;   // Radianos (barrel rotation)
    double timestamp; // Segundos de alta precisão
} StrokePoint;

// Callback fornecido pelo Core/AppModel para obter o buffer de escrita de um tile
typedef uint16_t* (*TileAcquireWriteFn)(
    void* user_ctx,
    int32_t tile_x,
    int32_t tile_y,
    bool create_if_empty
);

void brush_stroke_begin(BrushEngine* engine, const BrushPreset* preset, TileAcquireWriteFn cb, void* user_ctx);
void brush_stroke_update(BrushEngine* engine, const StrokePoint* point);
void brush_stroke_end(BrushEngine* engine);
```

#### B. Pipeline Matemático do Traço (5 Estágios)

1. **Estabilização em Tempo Real (`stroke_math.c`):**
   * Mesas digitalizadoras capturam micro-tremores fisiológicos da mão. A engine oferece dois modos combináveis:
     * *Média Móvel Exponencial Ponderada (EMA):* Filtra ruído de alta frequência mantendo resposta imediata.
     * *String Pull (Lazy Mouse):* Define um raio virtual ao redor do cursor; a ponta do pincel só se move quando a corda virtual estica totalmente, permitindo curvas longas e precisas para contornos de personagens.
2. **Interpolação Sub-Pixel via Spline Catmull-Rom Centrípeta:**
   * Diferente da Catmull-Rom uniforme (que gera laços e "bicos" em movimentos rápidos e fechados), a parametrização **centrípeta** ($\alpha = 0.5$) garante matematicamente ausência de auto-interseções.
   * A engine calcula o comprimento de arco (*arc-length*) da curva e emite pontos intermediários (*Dabs*) a intervalos constantes de distância (ex: `spacing = 0.5px`), eliminando o efeito de "colar de bolinhas" em traços velozes.
3. **Pós-Correção ao Levantar a Caneta (*Post-Correction*):**
   * Ao receber `brush_stroke_end()`, a engine analisa os últimos milissegundos do traço, corrige desvios bruscos causados pela perda de contato da ponta física com a mesa e aplica afinamento progressivo (*taper-out*) na cauda da linha.
4. **Avaliador de Dinâmicas via LUTs (*Look-Up Tables*):**
   * Cada pincel pré-calcula tabelas de 256 entradas (`float lut[256]`) mapeando **Pressão**, **Velocidade** e **Inclinação (Tilt)** para:
     * Raio da ponta (*Size*)
     * Opacidade e Fluxo (*Opacity / Flow*)
     * Achatamento e Ângulo (*Roundness / Angle*)
     * Mistura de Cor (*Color Stretch*)
5. **Rasterização Vetorial SIMD (`simd_kernels.c`):**
   * Para cada *dab* emitido, a engine calcula a *bounding box* em coordenadas de *tiles*, invoca `TileAcquireWriteFn` apenas para os blocos tocados e executa o kernel de pintura usando intrínsecas **AVX2** (`__m256i`, processando 4 pixels `RGBA16` por instrução) ou **ARM NEON**.

#### C. Os Quatro Perfis Nativos de Estúdio

| Perfil | Algoritmo Interno | Comportamento Artístico |
| :--- | :--- | :--- |
| **1. Genga / Sketch Pencil** | Mapeamento espacial de grão (`canvas_x & 255`, `canvas_y & 255`) modulado pela pressão e *tilt*. | Simula grafite sobre papel *washi* ou sulfite: pressão leve tinge apenas o topo das fibras; pressão forte preenche os vales. |
| **2. Douga / G-Pen Binária** | Limiar rígido (*Hard Threshold* sem anti-aliasing) + Trava de Canal RGB puro (`#000000`, `#0000FF`, `#FF0000`). | Garante traços 100% sólidos e fechados para que o balde de tinta (*PaintMan style*) preencha áreas instantaneamente sem halos brancos. |
| **3. Cel-Shading / Lasso Fill** | *Scanline Flood Fill* com fechamento morfológico de lacunas (*Gap Closing*) e expansão de +1px sob a linha binária. | Pintura base (*Shiage*) ultrarrápida lendo camadas de referência (*Reference Layers*) sem precisar mesclar traço e cor. |
| **4. Painterly / Watercolor** | Amostragem contínua do canvas (*Pickup Buffer*) misturada ao pigmento ativo em 16 bits lineares + escurecimento de borda. | Transições suaves de cor, mistura úmida e pintura de cenários (*Haikei*) sem degraus tonais. |

#### D. Formato Binário de Pontas e Texturas (`.bdab`)
Para manter zero dependências externas na engine, pontas customizadas e texturas de papel são armazenadas em um formato binário minimalista próprio:
* **Cabeçalho (16 bytes):** `magic ("BDAB")`, `width (uint32)`, `height (uint32)`, `flags (uint32)`.
* **Payload:** Array contínuo de `uint16_t` em escala de cinza (`width * height * 2 bytes`), lido diretamente via `fread` ou mapeamento de memória (`mmap`).

---

### 3.3. Camada 3: Modelo de Aplicação e Produção (`app_model/`) — C++20

O `app_model/` orquestra toda a lógica de estúdio, mantendo o estado do projeto completamente independente da interface gráfica.

#### A. Modelo Sincronizado: Eixo Temporal Vertical Único (X-Sheet)
**Decisão de design (v1.2):** o tempo no Yarigai corre **para baixo**. A *X-Sheet* vertical é a **única** representação de tempo do produto — não existe timeline horizontal (ver fundamentação e regras em §3.4.D). Cada `TimelineTrack` é uma **coluna** da folha; cada frame é uma **linha** lida de cima para baixo; o índice do vetor de células *é* o número do frame:

```cpp
struct SubLayerNode {
    uint64_t id;
    std::string name;               // Ex: "Line", "Shadow_Mark", "Color_Fill", "Rough"
    BlendMode blend_mode;           // Normal, Multiply, Screen, Add, Overlay
    float opacity;                  // 0.0f a 1.0f
    bool is_reference_layer;        // Usada pelo balde de tinta para detectar contornos
    bool is_clipping_mask;          // Recortada pela silhueta da camada base abaixo
    bool visible_in_export;         // Falso para rascunhos Genga e guias
    SparseTileGrid tile_grid;       // Ponteiro para os tiles no core/
};

struct DrawingAsset {
    uint64_t asset_id;              // ID único no Cel Bank (ex: Desenho "1", "2", "2A")
    std::string label;              // Rótulo exibido na X-Sheet
    std::vector<SubLayerNode> layers;
};

struct ExposureCell {
    uint64_t drawing_asset_id;      // 0 = quadro vazio; >0 = referência ao Cel Bank
    CellMark mark;                  // Keyframe (● Genga), In-Between (○ Douga), Breakdown
    std::string action_memo;        // Anotações de direção e timing
};

struct TimelineTrack {
    uint64_t track_id;
    std::string name;               // Ex: "Cel A", "Cel B", "BG_Sky"
    TrackKind kind;                 // AnimationFolder, StaticRaster, PegGroup, Audio, Camera
    double depth_z;                 // Coordenada de profundidade para paralaxe 2.5D
    std::vector<ExposureCell> timeline_frames; // COLUNA vertical: [i] = linha i da X-Sheet (frame i)
    TransformCurveSet transform_curves;        // Curvas Bézier de Posição, Rotação, Escala
};
```

#### B. Light Table (Mesa de Luz / Onion Skin)
O controlador da *Light Table* calcula em tempo real quais desenhos adjacentes devem ser projetados no viewport:
* **Modo Relativo ao Cel (Padrão Japonês):** Localiza os $N$ *desenhos distintos* anteriores e posteriores no `Cel Bank`, ignorando por quantos quadros eles ficaram repetidos na *X-Sheet* (vital quando se anima *on twos* ou *on threes*).
* **Modo Absoluto por Frame:** Exibe exatamente o conteúdo dos quadros $F-1$, $F-2$, $F+1$, $F+2$ na linha do tempo.
* **Tintura e Curva de Decaimento:** Aplica multiplicação cromática configurável (ex: vermelho/magenta para quadros passados, azul/ciano para futuros) e atenuação progressiva de opacidade diretamente no shader de composição da GPU.

#### C. Câmera 2.5D, Hierarquia de Pegs e Pós-Produção (*Satsuei*)
A câmera funciona como uma lente matemática projetada sobre o espaço 2.5D das camadas:
* **Hierarquia de Pegs:** Permite encadear transformações (ex: um *Peg* pai realiza um *pan* panorâmico suave enquanto um *Peg* filho aplica tremor de impacto *camera shake*).
* **Multiplane Automático:** Cada `TimelineTrack` possui uma coordenada `depth_z`. Ao mover a câmera nos eixos `X`, `Y` ou `Z` (*Dolly*), a matriz de projeção aplica paralaxe perspectiva automaticamente entre fundo, planos médios e personagens.
* **Medidor de Câmera (*Field Chart*):**
  * Converte coordenadas de pixels para a grade óptica tradicional de **12-Field** ou **16-Field** (padrão *100 Tap*).
  * Calcula a velocidade instantânea da lente (`pixels/frame`) e emite alerta visual de *judder* quando o deslocamento lateral excede o limite confortável para 24 fps.
  * Monitora a taxa de ampliação (*Zoom*) em relação à resolução nativa dos *tiles*, avisando quando o zoom ultrapassa a escala 1:1.
* **Editor de Curvas (*Graph Editor*):**
  * Avalia curvas Bézier cúbicas 2D $(x(t), y(t))$ onde $x$ é o tempo (frames) e $y$ é o valor do parâmetro. Para encontrar $y$ dado um frame exato $F$, o avaliador resolve $x(t) - F = 0$ utilizando o **método numérico de Newton-Raphson** (convergindo em 4 a 5 iterações com precisão de ponto flutuante dupla).
  * Suporta visualização tanto em **Value Graph** (valor absoluto $\times$ tempo) quanto em **Speed Graph** (derivada $\frac{dy}{dt}$, velocidade de aceleração/desaceleração).
  * **Eixo temporal vertical (§3.4.D):** o eixo $x$ (frames) do gráfico é desenhado **para baixo**, alinhado às linhas da *X-Sheet* — o tempo nunca é lido da esquerda para a direita em nenhum painel do produto.

#### D. Sistema de Áudio (`app_model/audio/`)
* **Decodificação via FFmpeg:** Lê arquivos `.wav`, `.mp3`, `.ogg`, `.flac` e `.aac` usando `libavformat`, `libavcodec` e `libswresample`, convertendo tudo para um buffer uniforme em memória **PCM Float 32-bit estéreo a 48 kHz**.
* **MIP-Maps de Waveform:** Pré-calcula blocos hierárquicos de picos de amplitude (`min`/`max`) para renderização instantânea da forma de onda na **coluna vertical de som** da *X-Sheet* (onde o animador anota as sílabas de diálogo *Serifu*) e durante o *scrubbing* vertical da agulha.
* **Frame Scrubbing Sem Estalos:** Ao arrastar a agulha para cima/baixo na *X-Sheet* vertical, o motor extrai a fatia exata de amostras correspondente ao quadro atual ($\text{offset} = \lfloor \frac{\text{frame}}{\text{FPS}} \times 48000 \rfloor$), aplicando uma rampa de *fade-in / fade-out* de 3 milissegundos nas extremidades para eliminar ruídos de clique.

#### E. Pipeline de Exportação em Alta Qualidade (`app_model/export/`)
Executado de forma assíncrona em um `QThreadPool` dedicado (*headless render*), sem bloquear a interface:
1. **Composição Linear 16-bit:** Lê os *tiles* ativos de cada camada no frame $N$, aplica transformações de câmera 2.5D e modos de mesclagem.
2. **Suavização Pós-Pintura (*Post-Paint Anti-Aliasing*):** Filtro opcional (inspirado no *OLM Smoother*) que detecta contornos binarizados e aplica anti-aliasing direcional apenas na saída final, mantendo o arquivo de trabalho 100% binário.
3. **Saídas Suportadas:**
   * *Sequências Lossless:* **PNG** (8/16-bit *Straight Alpha*), **TGA** e **OpenEXR** (com opção de *Split Layer Export* gerando pastas separadas por *Cel* respeitando a *X-Sheet*).
   * *Vídeos Master & Preview:* Encoding nativo via **FFmpeg** em **Apple ProRes 4444** (preservando canal alfa), **DNxHR**, **FFV1** (lossless) e **MP4 (H.264/H.265)** com opção de *burn-in* de timecode, número do corte (*Cut #*) e frame atual.
   * *Interoperabilidade de Estúdio:* Geração automática de script **`.jsx`** para *Adobe After Effects*, recriando a estrutura de camadas, tempos de exposição da *X-Sheet* e keyframes de câmera.

---

### 3.4. Camada 4: Interface e Renderização GPU (`ui_qt6/`) — C++20 + Qt 6

A interface é construída sobre **Qt 6** (`QtWidgets` + `QRhiWidget`), projetada para resposta tátil imediata e alternância limpa de contexto.

#### A. Pipeline de Baixa Latência da Mesa Digitalizadora
* Eventos `QTabletEvent` (operando a 200–300 Hz em mesas Wacom, Xencelabs e Huion) são interceptados na thread de entrada e inseridos em uma **fila circular lock-free (SPSC Ring Buffer)**.
* O consumidor processa os pontos na *Brush Engine* e marca apenas os retângulos dos *tiles* modificados (`DirtyRects`).

#### B. Viewport Acelerado por Hardware (`QRhiWidget`)
* Utiliza a **Qt Rendering Hardware Interface (`QRhi`)**, rodando nativamente sobre **Vulkan** (Windows/Linux), **Direct3D 11/12** (Windows) ou **Metal** (macOS).
* **Upload Parcial de Texturas:** A cada frame de tela (120/144 Hz), apenas os *tiles* marcados como *dirty* são enviados para um *Texture Atlas* ou *Texture Array* na GPU.
* **Composição e Overlays em Shaders:** A GPU compõe todas as camadas, calcula a tintura da *Light Table*, aplica a matriz 2.5D da câmera e desenha guias vetoriais nítidas (*Safe Frames*, *Field Chart*, *Motion Path* da câmera e máscara *Passepartout*).

#### C. Workspaces Modulares (`QDockWidget`)
1. **Workspace 1 — Draw / Sakuga:** Focado no desenho puro. Canvas amplo, *X-Sheet* vertical à direita, controles rápidos da *Light Table*, roda de cores e biblioteca de pincéis.
2. **Workspace 2 — Camera / Satsuei:** Focado na fotografia e movimento. Viewport com grade *Field Chart* e telemetria do *Medidor de Câmera* (alerta de *judder* e zoom 1:1), a mesma ***X-Sheet* vertical** (com colunas de câmera e keyframes) e *Graph Editor* (Value/Speed Graph com **eixo temporal vertical**, desenhado via `QPainter` acelerado).

#### D. Timeline Vertical Obrigatória (X-Sheet) — Decisão de Design (15/12/2026)

> **Decisão:** **todo o eixo temporal do Yarigai é vertical.** A única interface de tempo do produto é a *X-Sheet* (folha de exposição), lida de **cima para baixo** — o tempo aumenta descendo a tela. **Não existe timeline horizontal no Yarigai**, em nenhum workspace.

**Fundamentação (estudo das ferramentas de estúdio e da prática tradicional):**

1. **A folha de exposição de papel é o documento central do fluxo de estúdio.** O *X-Sheet* tradicional é uma grade de ~80 linhas (frames) × ~10 colunas (camadas/níveis): os frames descem a página, cada célula registra o desenho exposto e sua duração, e a folha é o **contrato de timing** lido em conjunto por direção, animação, *Genga/Douga*, pintura, composição e câmera. Preservar a orientação do papel preserva o contrato.
2. **Referências de mercado confirmam a X-Sheet vertical como visão primária para desenhado à mão:** o OpenToonz chama a visão vertical de *Xsheet* e a horizontal apenas de "*Timeline*, contraparte horizontal" (mesmas funções, outra orientação); a Toon Boom Harmony declara explicitamente que a *Xsheet view* é "otimizada para animação tradicional e *paperless*", enquanto a *Timeline view* é otimizada para animação digital/*cut-out*; o TVPaint mantém o *Timesheet* vertical com notação tradicional de exposição. O Yarigai é um software de **desenho quadro a quadro no fluxo japonês** — portanto a orientação correta é a vertical.
3. **Vantagens concretas da leitura vertical para o animador:**
   * **Adjacência física = adjacência temporal:** o desenho anterior é *literalmente a linha acima* — é a mesma metáfora da *Light Table* (onion skin) e do papel sob a mesa de luz.
   * **Cursor = agulha:** coluna de números de frame fixa à esquerda com uma **linha horizontal descendo** reproduz o gesto de seguir a folha com o dedo/agulha durante o *playback*.
   * **Exposição legível de relance:** *on twos/threes* vira um traço vertical contínuo na célula (linha de *hold*) — a duração do desenho é **comprimento vertical**, não largura horizontal.
   * **Rolagem natural em cenas longas:** a janela rolável é infinita no eixo do tempo, sem colapsar os nomes de desenho (que ficam no cabeçalho de coluna, sempre visíveis).
   * **Teclado coerente com o tempo:** `↑`/`↓` = frame anterior/próximo, `Home`/`End` = primeiro/último frame — as setas andam na mesma direção em que o tempo corre.

**Regras arquiteturais derivadas (vinculantes):**

1. **Modelo (`app_model/`):** uma única fonte de verdade — `TimelineTrack::timeline_frames` é um **vetor coluna** indexado pelo número do frame. Não há modelo "horizontal" paralelo nem conversões de orientação.
2. **Widget (`ui_qt6/`):** `XSheetWidget` vertical em `QDockWidget`; cabeçalho de colunas (camadas) **fixo no topo**, coluna de números de frame **fixa à esquerda**, rolagem **exclusivamente vertical = tempo**, cursor de reprodução = linha horizontal que desce. Localização: direita no *Workspace Draw/Sakuga*, painel inferior no *Workspace Camera/Satsuei* — mesma classe, mesmo modelo.
3. **Graph Editor:** eixo de tempo desenhado **para baixo**, alinhado às linhas da X-Sheet (§3.3.C). O eixo horizontal do gráfico passa a ser o **valor** do parâmetro.
4. **Áudio:** forma de onda na **coluna vertical** de som; *scrubbing* arrastando a agulha para cima/baixo (§3.3.D).
5. **Navegação e transporte:** setas `↑`/`↓`, `Page Up`/`Page Down`, barra de espaço (play) move o cursor vertical; a *timeline* nunca é invocada como painel horizontal.
6. **Proibição de regressão:** nenhuma fase futura pode introduzir timeline horizontal como interface primária sem uma revisão explícita desta decisão no .md da spec. Se um dia for necessária uma visão horizontal para *cut-out*, ela será derivada (espelhada) da X-Sheet, nunca a fonte de dados.

---

## 4. Estratégia de Gerenciamento de Memória e Blindagem contra Vazamentos

Para garantir estabilidade em sessões de trabalho de várias horas com arquivos pesados:

1. **Orçamento de Memória no Histórico (*Undo Memory Budget*):**
   * A `UndoStack` monitora o tamanho total dos *tiles* retidos pelo histórico (ex: limite configurável de 4 GB). Ao atingir o teto, os passos mais antigos são comprimidos com **LZ4** e transferidos para um arquivo de *swap* temporário em SSD, mantendo a RAM sob controle.
2. **Cache LRU de Playback:**
   * Durante a reprodução de cenas longas, um gerenciador **LRU (Least Recently Used)** mantém descomprimidos na RAM apenas os frames dentro de uma janela ativa ao redor da agulha (ex: `frame_atual ± 45`), mantendo os demais comprimidos.
3. **Ciclo de Vida RAII na GPU:**
   * Todas as texturas alocadas via `QRhiTexture` são encapsuladas em wrappers RAII que enfileiram a liberação na GPU assim que uma camada é ocultada, excluída ou o projeto é fechado.
4. **Telemetria Determinística e Sanitizers no CI:**
   * O `core/` mantém contadores atômicos globais (`active_tiles_count` e `pooled_tiles_count`). Em builds de teste, um `assert(active_tiles_count == 0)` ao fechar o documento garante matematicamente que nenhum bloco de pixel vazou.
   * O pipeline de build inclui perfis dedicados com **AddressSanitizer (`-fsanitize=address`)**, **LeakSanitizer (`-fsanitize=leak`)** e **UndefinedBehaviorSanitizer (`-fsanitize=undefined`)**, além de instrumentação opcional com **Tracy Profiler**.

---

## 5. Estrutura de Diretórios e Build (CMake)

```text
Yarigai-Animate/
├── README.md                           # Apresentação do produto e créditos (Inkspoty)
├── .gitignore                          # build/, artefatos de teste
├── CMakeLists.txt                      # Build root (C11, C++20, Qt6, Sanitizers, AVX2)
├── cmake/
│   └── CompilerWarningsAndSanitizers.cmake
├── core/                               # [CAMADA 1: IMUTÁVEL - C11 Puro]
│   ├── CMakeLists.txt
│   ├── include/core/
│   │   ├── types.h                     # Primitivos, PixelFormats (RGBA16), StrokePoint
│   │   ├── tile_memory.h               # TilePool, Arenas, CoreTile e Copy-on-Write
│   │   ├── archive_io.h                # Serialização binária versionada + XXH3 + LZ4
│   │   └── telemetry.h                 # Contadores atômicos de memória e asserts
│   └── src/
│       ├── tile_memory.c
│       ├── archive_io.c
│       └── telemetry.c
├── brush_engine/                       # [CAMADA 2: PROPRIETÁRIA - C11/C++20 + SIMD]
│   ├── CMakeLists.txt
│   ├── include/brush/
│   │   └── brush_engine.h              # Fronteira C pura com tipos opacos e callbacks
│   └── src/
│       ├── brush_engine.c              # Gerenciamento de contexto e scratchpads
│       ├── stroke_math.c               # Estabilizador, Post-Correction e Catmull-Rom
│       ├── dab_generator.c             # Pontas paramétricas e leitor binário .bdab
│       ├── pixel_blender.c             # Mistura 16-bit, Pigment Mixing e Binarização
│       ├── paper_grain.c               # Textura espacial de papel (bitmasking rápido)
│       └── simd_kernels.c              # Kernels vetorizados AVX2 / NEON + fallback C
├── app_model/                          # [CAMADA 3: LÓGICA DE ESTÚDIO - C++20]
│   ├── CMakeLists.txt
│   ├── include/model/
│   │   ├── document.hpp                # CelBank, DrawingAssets, SubLayers e Máscaras
│   │   ├── xsheet_timeline.hpp         # Folha de exposição vertical (eixo temporal único, §3.4.D)
│   │   ├── light_table.hpp             # Regras de Onion Skin relativo e absoluto
│   │   ├── undo_stack.hpp              # Histórico Copy-on-Write com swap LZ4 em disco
│   │   ├── fill_tool.hpp               # Scanline Flood Fill com Gap Closing e Ref Layer
│   │   ├── camera/
│   │   │   ├── camera_rig.hpp          # Pegs 2.5D, paralaxe Z e matrizes de projeção
│   │   │   ├── curve_evaluator.hpp     # Bézier cúbica (Newton-Raphson) e Speed Graph
│   │   │   └── field_metrics.hpp       # Conversão Pixels <-> Fields e alerta de judder
│   │   ├── audio/
│   │   │   └── audio_track.hpp         # Decodificador FFmpeg PCM 48kHz e MIP-maps waveform
│   │   └── export/
│   │       └── render_pipeline.hpp     # Render headless PNG/EXR, ProRes/MP4 e script .jsx
│   └── src/
├── ui_qt6/                             # [CAMADA 4: INTERFACE & GPU - C++20 + Qt 6]
│   ├── CMakeLists.txt
│   ├── src/
│   │   ├── main.cpp
│   │   ├── input/
│   │   │   ├── tablet_handler.cpp      # Captura de QTabletEvent em alta frequência
│   │   │   └── spsc_ring_buffer.hpp    # Fila circular lock-free entre UI e Engine
│   │   ├── viewport/
│   │   │   ├── rhi_canvas_widget.cpp   # QRhiWidget com upload parcial de Dirty Tiles
│   │   │   └── camera_overlay.cpp      # Safe Frames, Field Chart, Motion Path e Passepartout
│   │   ├── audio/
│   │   │   └── audio_output.cpp        # Saída de baixa latência e frame scrubbing
│   │   └── workspaces/
│   │       ├── draw_workspace/         # X-Sheet vertical, Light Table, Brush & Color Docks
│   │       └── camera_post/            # Medidor de Câmera, X-Sheet e Graph Editor (eixo t vertical)
│   └── resources/
│       ├── shaders/                    # Shaders Vulkan/GLSL/HLSL/Metal (.vert / .frag)
│       ├── icons/                      # Ícones vetoriais SVG
│       └── themes/                     # Folhas de estilo QSS (Dark Studio Theme)
└── tests/                              # Suíte de Testes Automatizados (CTest)
    ├── core_tests/                     # Testes de estresse de TilePool e Copy-on-Write
    ├── brush_golden_tests/             # Testes visuais pixel-a-pixel (saída .pam)
    └── camera_math_tests/              # Validação de curvas Bézier e matrizes 2.5D
```

---

## 6. Roadmap Sugerido de Implementação

Para construir o software de forma incremental, validando cada camada antes de avançar para a próxima:

* **Fase 1 — Fundação & Prova de Conceito (`core/` + `brush_engine/`):**
  * Implementar o `TilePool` em C11 (`128×128 RGBA16`) com contagem de referência atômica.
  * Implementar a spline *Catmull-Rom* centrípeta, o estabilizador e o rasterizador de *dabs* (modo 16-bit e modo binário), exportando imagens `.pam` em testes automatizados para validar a qualidade do traço sem interface gráfica.
  * **Estágio 1b (15/12/2026) — Melhorias da brush engine:** o anexo `melhorias_e_otimiza_es_da_brush_engine.md` é **incorporado a esta spec como roteiro** do módulo. Entregue nesta etapa (vitórias rápidas): **afine de entrada** (`BrushPreset.taper_start_dabs`, curva suave 0→1 nos primeiros dabs — §1.4), **pós-correction no PenUp** (`BrushPreset.post_correction_tol`: Ramer-Douglas-Peucker + re-render a partir das pré-imagens dos tiles, com desligamento seguro por cap/malloc — §1.3, cumpre o mandato §3.2.B.3) e **entrada sem compressão** (§2.1). *Roadmap pendente do anexo:* filtro One-Euro (substitui EMA), LUTs para `powf`, rasterização em thread de trabalho, thread-pool de tiles, máscaras binárias empacotadas em `uint64_t`, *Wet Ink Overlay* e caches de camada Bottom/Top; os controles de UI do anexo mapeiam para campos já existentes de `BrushPreset`.
* **Fase 2 — Viewport Interativo & Desenho Básico (`ui_qt6/` + `app_model/`):**
  * Criar a janela Qt6 com `QRhiWidget` fazendo upload apenas dos *dirty tiles*.
  * Conectar o `QTabletEvent` via *Ring Buffer* lock-free e implementar o `UndoStack` baseado em *Copy-on-Write*.
  * **Estágio 2a (15/12/2026):** viewport por software (`QImage`) para validar o fluxo completo *input → brush engine → tiles → tela* e o executável `yarigai` com identidade Inkspoty; a fronteira de composição fica isolada em `Document::compositeToRgba8()` para o `QRhiWidget` (2b) substituí-la sem tocar no resto.
  * **Estágio 2b-1 (15/12/2026):** viewport GPU — `CanvasWidget` convertido para **`QRhiWidget` público (Qt 6.12) + backend Vulkan**, shaders `qsb` (SPI-R-V, `qt6_add_shaders`), *fullscreen triangle* com *nearest sampling* e o composto de software (`compositeToRgba8`) carregado como textura; fallback por software (`QPainter`) se dispositivo ou shaders falharem. **Espelho do eixo Y corrigido** (`setMirrorVertically(true)` — coord. y do QRhi cresce para baixo): o traço segue a caneta em ambos os eixos. Entrada de eventos sem compressão (`Qt::AA_CompressHighFrequencyEvents = false`, anexo melhorias §2.1 — no Wayland o default comprime mouse-moves).
* **Fase 3 — Fluxo de Animação Japonês (`X-Sheet` + `Light Table` + `Fill Tool`):**
  * Implementar o `CelBank` separado da grade de exposição (`ExposureCell`), a ***X-Sheet* vertical como única interface de tempo** (eixo temporal vertical obrigatório — §3.4.D; `XSheetWidget` desde o primeiro commit, sem etapa horizontal descartável), a *Light Table* (relativa e absoluta) e o balde de tinta com fechamento de lacunas lendo camadas de referência.
  * **Estágio 3a (15/12/2026):** `CelBank` (`DrawingAsset` com grade própria) + `XSheet` (colunas = tracks, `cells[f]` = linha do frame) + `XSheetWidget` vertical no dock (cabeçalho fixo, cursor descendo, auto-exposição, setas ↑/↓) + `UndoStack` com entradas por dono (undo/redo transversal de frames).
  * **Estágio 3b (15/12/2026):** Light Table com modo **relativo ao cel** (holds não consomem a janela — padrão japonês) e **absoluto por frame**, silhueta tingida magenta/ciano com decaimento de opacidade near→far, aplicada no compositor de software; o shader da GPU (Fase 2b) recebe a mesma resolução de `LightTable::resolve()`.
  * **Estágio 3c (15/12/2026):** *Fill Tool* — `Scanline Flood Fill` com **Gap Closing** (fecho morfológico dilata→erode, raio até 16 px), tolerância de cor, leitura de **camada de referência** (contorno em outra grade) com **expansão +1px sob a linha** (nunca reescreve o traço do próprio alvo), integrado ao `UndoStack` (1 entrada por clique) e à UI (menu *Ferramentas*: `B` pincel / `G` balde).
  * **Estágio 3d (15/12/2026):** **Edição na X-Sheet** — menu de contexto por célula (expor desenho do Cel Bank, novo desenho aqui, marcar ●/○/—, renomear, limpar) + atalhos (`Delete`, `K`, `I`), com **undo estrutural unificado**: `UndoStack` ganhou entradas `UndoKind::Sheet` (snapshot da folha + rótulos, minúsculo perto dos tiles) que se intercalam LIFO com as entradas de pixels — Ctrl+Z desfaz pixel e estrutura na ordem correta.
* **Fase 4 — Pós-Produção, Áudio e Exportação (`Satsuei`):**
  * Adicionar o sistema de áudio (FFmpeg PCM + *frame scrubbing*), o workspace de **Câmera 2.5D** (*Field Chart*, *Medidor de Câmera* e *Graph Editor* Bézier) e o pipeline de exportação *headless* (PNG/EXR 16-bit, ProRes 4444, MP4 e script `.jsx`).