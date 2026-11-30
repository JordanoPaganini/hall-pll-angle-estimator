# Leitura dos sensores Hall: do pino ao snapshot

O módulo `HallEncoder` acompanha os três sinais digitais do rotor no STM32F407VET6. Seu resultado principal é um **snapshot**: uma cópia coerente do último estado Hall, do setor elétrico, do intervalo medido e dos diagnósticos. Ele não calcula velocidade a cada borda. As funções que convertem o intervalo em rad/s ou rpm estão em [Cálculos derivados do rotor](calculos-rotor.md).

O nome *encoder* identifica o módulo da aplicação; este código lê **três sensores Hall**, não um encoder incremental de quadratura nem o driver Hall genérico da ST. A justificativa da escolha do TIM2 está na [documentação de engenharia](https://app.notion.com/p/3e0e56aa8ef9814d97dec4ebafc297a5).

## 1. Antes de ler o código: três ideias

1. **Estado Hall:** H1, H2 e H3 formam três bits. H1 é o bit menos significativo; por isso `101` significa H3 = 1, H2 = 0, H1 = 1. Para a sequência convencional, seis dos oito estados são utilizáveis; `000` e `111` são inválidos.
2. **Captura de entrada:** quando uma mudança de nível passa pelo filtro digital, o próprio TIM2 copia seu contador (`CNT`) para um registrador de captura (`CCR1`, `CCR2` ou `CCR3`). Esse número é o **timestamp**, em ticks. Ele marca a borda filtrada, com o atraso próprio do filtro, e não muda se a CPU atender à interrupção depois.
3. **Setor elétrico:** cada um dos seis estados válidos recebe um índice de 0 a 5. O índice descreve apenas um setor elétrico; ele não identifica uma posição mecânica absoluta do eixo.

```mermaid
flowchart LR
    A["Borda em H1, H2 ou H3"] --> B["TIM2 grava CNT em CCR1, CCR2 ou CCR3"]
    B --> C["TIM2 gera interrupção"]
    C --> D["ISR lê captura, canal e três níveis GPIO"]
    D --> E{"Estado e transição coerentes?"}
    E -->|sim| F["Atualiza setores da transição, timestamp e intervalo"]
    E -->|não| G["Conta erro e invalida dados afetados"]
    F --> H["Publica snapshot"]
    G --> H
    H --> I["Aplicação lê uma cópia coerente"]
```

## 2. Onde está cada responsabilidade

| Local | Responsabilidade |
| --- | --- |
| `Core/Src/main.c` | Agrupa a configuração do motor e chama `HallPll_Start`, que inicializa também a captura Hall. |
| `Core/Src/stm32f4xx_it.c` | Entrega a IRQ do TIM2 ao módulo. O bloco `USER CODE` retorna antes do despachante HAL gerado. |
| `Modules/HallEncoder/Src/hall_encoder.c` | Lê o periférico, decodifica as transições, detecta parada, mantém diagnósticos e publica o snapshot. |
| `Modules/HallEncoder/Inc/hall_encoder.h` | Expõe configuração, tipos, indicadores de validade e funções públicas. |
| `Modules/HallEncoder/Src/rotor_measurements.c` | Converte um snapshot válido na velocidade que o chamador pediu. |

O arquivo de captura tem funções auxiliares porque a leitura do timer, a validação e a publicação compartilham o mesmo estado de execução. Ele **não** implementa PLL, interpolação de ângulo, controle FOC ou cálculo periódico de velocidade. O [módulo do PLL](pll.md) consome o snapshot separadamente. A divisão das funções internas está resumida na seção 6.

### Hardware configurado

| Recurso | Configuração atual | Papel |
| --- | --- | --- |
| PA0 / PA1 / PA2 | Função alternativa AF1; entradas H1 / H2 / H3 | Ligam os três sinais aos canais do TIM2. A placa precisa fornecer níveis digitais e polarização adequados. |
| TIM2 CH1 / CH2 / CH3 | Captura direta, subida e descida; filtro `ICxF = 0010` | Registram cada borda em seu próprio `CCR`. O filtro exige quatro amostras consecutivas no clock de amostragem atual. |
| TIM2 CNT | Contagem livre de 32 bits; prescaler `PSC = 0` | Base temporal comum a todos os canais; uma borda não zera o contador. |
| TIM2 CH4 | Comparação interna, sem pino de saída | Gera uma interrupção após o prazo sem transições aceitas. |
| NVIC TIM2 | Prioridade 1 | Permite que uma futura IRQ de controle com prioridade maior interrompa o atendimento Hall sem alterar timestamps já capturados. |

O clock atual do contador é 84 MHz. `HallEncoder_Init` não usa esse valor como constante: lê PCLK1 da HAL, verifica no RCC se o divisor APB1 é maior que 1 e aplica o PSC efetivo do TIM2. As codificações `0xx` do campo APB1 significam divisor 1; somente `1xx` habilita a divisão e a regra de dobrar o clock do timer. O valor calculado, em **ticks por segundo**, fica no snapshot. Se a árvore de clock mudar durante a execução, o módulo precisará ser reinicializado; a aplicação atual não faz essa mudança.

## 3. Configurar e iniciar

A sequência usada em `main.c` é declarada na configuração abaixo. Para usar só a captura em outra aplicação, inicialize diretamente como neste exemplo.

```c
static const HallEncoderConfig hall_config = {
  .pole_pairs = 7U,
  .forward_sequence = {0x1U, 0x5U, 0x4U, 0x6U, 0x2U, 0x3U}
};

/* Depois de SystemClock_Config(), MX_GPIO_Init() e MX_TIM2_Init(): */
if (!HallEncoder_Init(&hall_config)) {
  Error_Handler();
}
```

Os valores da sequência representam, nessa ordem, `001 → 101 → 100 → 110 → 010 → 011`. **O índice do elemento é o setor**: `forward_sequence[0]` define o setor 0, e assim por diante. A ordem declarada é o sentido chamado de direto. Alterá-la muda a interpretação de setor e direção, não a fiação do TIM2. A configuração de referência tem 7 **pares** de polos. O limite de 500 rpm pertence à referência do motor; ele não participa do algoritmo e, por isso, não é um parâmetro da API.

| Campo de `HallEncoderConfig` | Precisa atribuir? | Significado e valor quando omitido |
| --- | --- | --- |
| `pole_pairs` | Sim | Número de pares de polos; deve ser maior que zero. Entra no cálculo de velocidade mecânica. |
| `forward_sequence[6]` | Sim | Seis estados distintos e válidos, em ordem circular. Estados vizinhos devem diferir em exatamente um bit. |
| `invert_mask` | Não | Cada bit 1 inverte o nível físico do Hall correspondente antes da decodificação. Omitido, vale 0: nenhum sinal é invertido. Use apenas se a polaridade elétrica exigir; não representa direção de giro. |
| `stop_timeout_ms` | Não | Prazo sem transição aceita para declarar parada. Omitido ou igual a 0, usa **1000 ms**. Outros valores devem caber em menos de meia volta do contador de 32 bits. |

Em C, os campos não citados na inicialização designada da estrutura estática recebem zero. Assim, `main.c` não precisa repetir os dois valores padrão. Para um motor com outra ordem Hall, ajuste a sequência agrupada no mesmo lugar; não edite a rotina de interrupção.

### `HallEncoder_Init(const HallEncoderConfig *config)`

- **Entrada:** ponteiro para a configuração acima. A função a lê durante a chamada e não guarda esse ponteiro.
- **Quando chamar:** uma vez, depois de configurar clock, GPIO e TIM2, antes de usar qualquer snapshot.
- **Resultado:** `true` se a sequência e os parâmetros são válidos e o timer foi iniciado; `false` para ponteiro nulo, segunda inicialização, sequência inválida, máscara de inversão fora dos três bits, clock indisponível ou timeout que não cabe na faixa suportada.
- **Efeito inicial:** lê o estado dos pinos e publica o setor, se válido. Marca rotor parado. Ainda não há timestamp nem intervalo: as flags respectivas são falsas.

## 4. O que acontece na interrupção

`TIM2_IRQHandler` em `Core/Src/stm32f4xx_it.c` chama `HallEncoder_TIM2_IRQHandler()`. Esta função pertence exclusivamente ao vetor TIM2; código de aplicação não deve chamá-la para obter dados. O `return` no bloco `USER CODE` impede que o `HAL_TIM_IRQHandler` gerado processe os mesmos flags uma segunda vez. A inicialização continua usando HAL; o caminho de cada borda usa registradores CMSIS para ter custo previsível.

O atendimento segue uma ordem deliberada:

1. **Identificar a captura.** Lê `TIM2->SR` (registrador de status). Para cada canal com flag pendente, lê o respectivo `CCR`. A leitura fornece o tick capturado e consome o flag de captura daquele canal. A ISR sabe, portanto, qual dos três pinos gerou a borda.
2. **Detectar perda ou ambiguidade.** Verifica sobrecaptura (`CCxOF`), múltiplos canais pendentes e novos flags após ler os três níveis GPIO. Sobrecaptura significa que outra borda substituiu uma captura ainda não atendida. Se timestamp, canal e estado puderem pertencer a bordas diferentes, o módulo conta o erro e perde a continuidade temporal em vez de inventar um intervalo. Os flags de status que exigem escrita são limpos conforme a semântica *rc_w0* do TIM2: escreve-se 0 somente no bit a limpar.
3. **Interpretar o estado.** Lê PA0/PA1/PA2 uma vez, aplica `invert_mask` e consulta a tabela estado → setor. Confere que o único bit alterado é o do canal capturado. Estados `000`/`111`, salto de setor e combinações impossíveis são rejeitados.
4. **Atualizar a referência temporal.** A captura guarda o setor anterior para validar a sucessão. Voltar ao setor anterior indica reversão para fins de descarte do intervalo. A primeira borda aceita estabelece timestamp. Havendo referência anterior no mesmo fluxo, a subtração sem sinal dos dois ticks produz `interval_ticks` (`ΔN`). Ela funciona também quando o contador de 32 bits passa de seu valor máximo para zero. Uma reversão descarta o intervalo transitório.
5. **Armar a parada.** Após uma transição aceita, CH4 recebe o tick capturado mais o prazo de parada. Uma captura rejeitada não adia o timeout. Quando CH4 vence, a ISR marca `stopped = true`, invalida o intervalo e desabilita novas interrupções desse comparador até a próxima transição aceita.
6. **Publicar.** Copia o estado essencial para o buffer inativo e troca o índice publicado. Não executa divisões, ponto flutuante, cálculo de rpm, log, espera ou alocação.

O timestamp vem do **hardware no instante da borda filtrada**. O estado GPIO é lido **quando a ISR executa**. Essa diferença é o motivo das verificações de ambiguidade. A duração da ISR não deve ser confundida com a precisão de um tick, com o atraso do filtro ou com a latência entre a captura e a entrada na ISR.

### Funções internas mais importantes

| Função privada | Papel |
| --- | --- |
| `HallEncoder_BuildSectorLookup` | Na inicialização, valida a sequência e constrói a busca rápida de setor por estado de três bits. |
| `HallEncoder_GetCounterFrequencyHz` | Deriva a frequência efetiva dos ticks a partir de PCLK1, APB1 e PSC. Executa somente na inicialização. |
| `HallEncoder_ProcessCapture` | Faz as verificações de canal e sequência e atualiza os setores da transição, timestamp e `ΔN`. |
| `HallEncoder_ResynchronizeState` | Mantém o estado elétrico observado, mas invalida timestamp e intervalo associados a uma sequência interrompida. |
| `HallEncoder_ArmStopCompare` / `HallEncoder_MarkStopped` | Programam e atendem o prazo sem comutações válidas. |
| `HallEncoder_Publish` | Publica uma versão completa do estado, inclusive flags e contadores de diagnóstico. |

Essas funções compartilham estado privado e não são APIs da aplicação. As máscaras `TIM_SR_*` e `TIM_DIER_*` no início de `hall_encoder.c` identificam flags de hardware usados só nessa implementação; expô-las em `hall_encoder.h` criaria uma dependência desnecessária para consumidores do snapshot. As constantes que o consumidor pode precisar, como número de setores e timeout padrão, estão no cabeçalho público.

## 5. Ler o resultado com segurança

### `HallEncoder_GetSnapshot(HallEncoderSnapshot *out)`

- **Entrada:** endereço de uma estrutura pertencente ao chamador; não pode ser `NULL`.
- **Quando chamar:** no `main` ou em uma ISR consumidora. Não chama HAL nem espera uma nova borda.
- **Resultado:** `true` e uma cópia completa se o módulo foi inicializado; `false` se `out` for nulo ou a inicialização ainda não tiver ocorrido.

A ISR é a única escritora. Ela prepara um dos dois buffers e publica seu índice depois de uma barreira de memória. O leitor desabilita interrupções por uma seção crítica curta enquanto copia o buffer publicado, depois restaura o estado anterior de interrupções. Isso impede que campos de eventos diferentes sejam misturados. `volatile` sozinho não daria essa garantia.

| Campo do snapshot | O que contém | Quando usar |
| --- | --- | --- |
| `hall_state` | Três bits H3.H2.H1 após eventual inversão | É a última leitura lógica, inclusive se `000` ou `111`. |
| `sector` | Índice 0 a 5 | Somente se `sector_valid`; caso contrário vale `HALL_ENCODER_SECTOR_UNKNOWN`. |
| `last_transition_tick` | Tick da última transição adjacente aceita | Somente se `timestamp_valid`. Após ressincronização o número antigo pode permanecer armazenado, mas sua flag é falsa. |
| `interval_ticks` | `ΔN` entre duas transições aceitas adjacentes | Somente se `interval_valid`. Vale 0 enquanto não há intervalo confiável. |
| `timer_tick_hz` | Frequência real do contador calculada na inicialização | Unidade: ticks/s. Não presume 84 MHz para outros clocks. |
| `pole_pairs` | Cópia do valor configurado para o motor | Sem unidade; necessário para converter velocidade elétrica em mecânica. |
| `direction` | Direto, reverso ou desconhecido | Diagnóstico da ordem de setores. Não é sinal da velocidade. |
| `stopped` | Parada inicial ou timeout de um segundo | Quando verdadeiro, consultas de velocidade retornam status `STOPPED` e valor zero. |
| `last_event_flags` e contadores | Problema do último evento e totais desde a inicialização | Auxiliam diagnóstico; os contadores abrangem estados/transições inválidos, ambiguidades, sobrecapturas, timeouts e reversões. |

`update_count` cresce a cada publicação relevante, inclusive um erro ou timeout. O snapshot pode conter um setor conhecido sem velocidade válida: conhecer a posição discreta por um nível Hall não fornece dois timestamps confiáveis. Após parada, o último timestamp aceito ainda pode ser histórico válido, mas o intervalo é invalidado. Após uma nova partida, é preciso restabelecer a referência e esperar outra transição para obter um novo intervalo.

## 6. Instrumentação opcional de ciclos

Por padrão, `HALL_ENCODER_PROFILE_ISR` vale **0**. Nessa compilação, o pré-processador remove os acessos ao contador `DWT_CYCCNT`, a inicialização do bloco de rastreamento, os acumuladores de estatística e o trecho de instrumentação na ISR. O módulo não habilita o DWT.

Para medir ciclos, defina `HALL_ENCODER_PROFILE_ISR=1` entre os símbolos do compilador para a configuração de build desejada e recompile o projeto inteiro. Só nessa variante a API abaixo existe:

### `HallEncoder_GetIsrStats(HallEncoderIsrStats *out)`

- **Entrada:** endereço não nulo para receber a cópia das estatísticas.
- **Quando chamar:** fora da ISR TIM2, após inicializar o módulo com a variante instrumentada.
- **Resultado:** `true` se o DWT foi habilitado; `false` para endereço nulo ou DWT indisponível. Informa amostras, último, mínimo, máximo e soma de ciclos.

Os ciclos medidos vão do início ao fim do handler. Uma interrupção de prioridade maior que o interrompa aumenta o valor; entrada e saída da exceção ficam fora dele. A carga Hall aproximada pode ser calculada fora da ISR por `frequência de transições × ciclos médios / frequência da CPU`. Ativar essa opção acrescenta trabalho ao caminho crítico, portanto os números de produção devem usar a configuração de build que será avaliada.

## 7. Testes executados e limites da evidência

O teste em `tests/hall_encoder_host_test.c` compila a lógica do módulo com registros STM32 simulados em `tests/stubs/stm32f4xx_hal.h`. Ele chama a decodificação privada diretamente para conferir sequências e resultados sem acrescentar ganchos à API de produção. Os comandos abaixo foram executados na pasta `STM32/hall_angle_estimator` com GCC de host e retornaram `hall_encoder_host_test: PASS`:

```sh
gcc -std=c11 -O2 -Wall -Wextra -Werror -pedantic -I Modules/HallEncoder/Inc -I tests/stubs tests/hall_encoder_host_test.c Modules/HallEncoder/Src/rotor_measurements.c -lm -o tests/hall_encoder_host_test.exe
./tests/hall_encoder_host_test.exe
gcc -std=c11 -O2 -Wall -Wextra -Werror -pedantic -DHALL_ENCODER_PROFILE_ISR=1 -I Modules/HallEncoder/Inc -I tests/stubs tests/hall_encoder_host_test.c Modules/HallEncoder/Src/rotor_measurements.c -lm -o tests/hall_encoder_profile_host_test.exe
./tests/hall_encoder_profile_host_test.exe
```

| Caso verificado no host | Resultado |
| --- | --- |
| Sequência direta, reversa, reversão e setor | Aprovado |
| Primeira captura, intervalo, aceleração e desaceleração | Aprovado |
| Estados `000`/`111`, estado repetido e salto inválido | Aprovado |
| Tratamento interno de ambiguidade e sobrecaptura | Aprovado |
| Parada, retomada e timeout após ressicronização | Aprovado |
| Subtração com volta do contador de 32 bits | Aprovado |
| Clock APB1 com e sem divisão, inclusive código `001`, e PSC diferente de zero | Aprovado |
| Padrões de `invert_mask` e timeout; DWT desligado e ligado | Aprovado |
| Valores e status das três velocidades | Aprovado |

Os builds **Release** e **Debug** do STM32CubeIDE foram executados após a mudança para `Modules`: **0 erros e 0 warnings** em cada um. Os testes de host não simulam o circuito de captura real, a largura de glitches, a tensão dos pinos nem a latência elétrica. Ensaios na placa ou HIL ainda precisam conferir ambos os flancos em CH1–CH3, a interrupção de CH4 após 1 s, a sequência física do motor, o filtro com PWM ativo e o pior tempo da ISR frente ao intervalo mínimo de aproximadamente 2,86 ms a 500 rpm e sete pares de polos.

`HallEncoder_GetDirection(snapshot)` recebe uma cópia do Hall e retorna direto, reverso ou desconhecido. Usa os dois setores da última transição disponível e nenhuma variável de sentido é publicada pela ISR.
