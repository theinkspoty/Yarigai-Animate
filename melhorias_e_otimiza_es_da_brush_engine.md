# Melhorias e Otimizações de Alto Nível: Brush Engine Proprietária

Este documento reúne o pipeline matemático de suavização de traço e as técnicas de otimização de baixo nível para atingir a fluidez, precisão e resposta tátil de softwares profissionais (como *Clip Studio Paint*, *PaintTool SAI* e *TVPaint*) usando **C11 / C++20 + SIMD** sem dependências externas.

---

## 1. Pipeline de Suavização Profissional (4 Estágios)

Para eliminar tremores sem criar sensação de atraso (*input lag*), a entrada da caneta passa por quatro etapas sequenciais:

### 1.1. Estabilização em Tempo Real (Durante o Traço)
* **One-Euro Filter (`1€ Filter`):** Filtro adaptativo que ajusta a intensidade da suavização conforme a **velocidade da caneta**:
  * *Movimento lento (detalhes/olhos):* Aumenta o filtro para remover micro-tremores fisiológicos (8–12 Hz).
  * *Movimento rápido (linhas longas/cabelo):* Reduz o filtro quase a zero para manter o traço colado na ponta física da caneta.
* **Lazy Mouse / String Pull (Corda Puxada):** Cria um raio virtual $R$ ao redor do cursor. O traço só avança quando o movimento estica totalmente essa corda virtual, permitindo curvas longas e limpas.

### 1.2. Reamostragem Sub-Pixel (Spline Centrípeta)
* **Spline Catmull-Rom Centrípeta ($\alpha = 0.5$):** Converte os pontos discretos enviados pela mesa digitalizadora (200–300 Hz) em uma curva contínua que passa exatamente pelos pontos de controle, sem criar laços ou "bicos" em curvas fechadas.
* **Sub-Pixel Spacing:** Caminha pela curva acumulando o comprimento de arco (*arc-length*) e emite *dabs* (carimbadas da ponta) a intervalos uniformes de `0.25px` a `0.5px`.

### 1.3. Pós-Correção ao Levantar a Caneta (*Post-Correction*)
* No evento `PenUp`, o motor analisa os últimos milissegundos do traço em menos de 2 ms:
  1. **Simplificação (Ramer-Douglas-Peucker):** Remove pontos redundantes e micro-ondulações de desaceleração, preservando cantos vivos onde o ângulo muda bruscamente.
  2. **Re-renderização via Copy-on-Write:** Substitui os *tiles* temporários do traço bruto pelo traço pós-corrigido antes de salvar o passo no histórico de *Undo*.

### 1.4. Tapering (Afinamento de Pontas)
* **Entrada (*Start Taper*):** Nos primeiros pixels do traço, multiplica o raio por uma curva suave de `0.0` até `1.0`, ignorando leituras iniciais ruidosas de pressão.
* **Saída (*End Taper*):** No `PenUp`, prolonga matematicamente os últimos pixels seguindo o vetor de velocidade final enquanto reduz o raio até `0.0`, criando pontas afiadas estilo bico de pena (*G-Pen*).

---

## 2. Otimizações de Alta Performance (Latência e Throughput)

### 2.1. Pipeline de Entrada Lock-Free e Predição
* **Desativar Compressão de Eventos no Qt6:** Configurar `Qt::AA_CompressHighFrequencyEvents = false` para receber todos os pacotes brutos da mesa digitalizadora (240–300 Hz).
* **SPSC Lock-Free Ring Buffer:** A thread da UI insere structs `StrokePoint` (32 bytes) em uma fila circular atômica sem mutex; uma *worker thread* dedicada consome e rasteriza continuamente.
* **Predição de Ponta (*Wet Ink Overlay*):** Projeta 1 a 2 frames à frente usando a derivada de velocidade/aceleração do `1€ Filter` e desenha esse micro-segmento temporário direto na GPU, eliminando qualquer atraso visual perceptível.

### 2.2. Layout de Memória Cache-Friendly
* **Zero Alocação no *Hot Path*:** Nenhum `malloc`/`new` durante o traço; toda interpolação e mistura usa *scratchpads* pré-alocados por *thread*.
* **Tiles Alinhados em 64 Bytes (`alignas(64)`):** Cada tile de `128×128` pixels em `RGBA16` ocupa exatamente **128 KB** (cabe no cache L2) e permite leituras/escritas vetoriais alinhadas sem penalidade de *cache line*.
* **LUTs (Look-Up Tables) no Cache L1:** Elimina chamadas pesadas (`powf`, `expf`, `sqrtf`) dentro do loop de pixel. Distâncias são comparadas ao quadrado ($d^2 \le R^2$) e curvas de dureza/pressão são lidas de arrays fixos de 1024 posições (`uint16_t lut[1024]` = 2 KB).

### 2.3. Aceleração Vetorial SIMD (AVX2 / NEON)
* **Mistura 16-bit em Paralelo:** Usando intrínsecas **AVX2** (`__m256i` + `_mm256_mulhi_epu16`), o loop interno processa **4 pixels `RGBA16` (16 canais) em uma única instrução** sem desvios condicionais (`if/else`).
* **Modo Binário Compactado (Douga / Anime):** Para lineart sem anti-aliasing, o motor opera com limiar rígido (*Hard Threshold*) e pode empacotar máscaras em `uint64_t` (64 pixels por inteiro), acelerando o preenchimento e detecção de bordas em 64x.

### 2.4. Paralelismo Espacial por Tile (Zero Mutex)
* Em pincéis grandes (ex: 500px+ cobrindo dezenas de tiles), a engine agrupa os *dabs* por coordenada `(tile_x, tile_y)` e distribui cada *tile* afetado para um *worker* do *Thread Pool* da CPU.
* Como cada *thread* escreve exclusivamente no seu próprio *tile*, não há bloqueios (`mutex`) nem contenção de memória.

### 2.5. Compositor Incremental na GPU (`QRhi`)
* **Upload Parcial (`Dirty Rects`):** Apenas os *tiles* modificados no frame atual são enviados para a textura na VRAM.
* **Cache de Camadas Estáticas:** Ao pintar na camada $N$, as camadas `1..N-1` ficam pré-compostas em `Bottom_Cache` e as camadas `N+1..Max` em `Top_Cache` na GPU, reduzindo a composição final a apenas 3 texturas independentemente de quantas camadas o projeto tenha.

---

## 3. Controles Expostos para o Artista na UI

| Parâmetro | Função Interna | Efeito Prático |
| :--- | :--- | :--- |
| **Stabilization (0–100)** | Ajusta `min_cutoff` e `beta` do `1€ Filter` | Suaviza tremores sem atrasar traços rápidos |
| **Lazy Rope (0–50 px)** | Define o raio `string_radius` do *String Pull* | Permite curvas longas e contínuas com precisão |
| **Post-Correction (0–10)** | Tolerância do *Douglas-Peucker* no `PenUp` | Limpa imperfeições ao terminar o traço |
| **Taper Start / End (%)** | Curva de multiplicação de raio nas pontas | Cria pontas afiadas de *G-Pen* automaticamente |
| **Binary Mode (ON/OFF)** | Ativa *Hard Threshold* + trava de canal RGB | Linha 100% sólida para balde de tinta de anime |