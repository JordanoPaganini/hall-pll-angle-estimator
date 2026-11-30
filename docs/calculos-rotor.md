# Cálculos derivados do rotor: velocidade sob demanda

O módulo `rotor_measurements` converte um intervalo medido entre transições Hall em uma grandeza física **apenas quando uma função é chamada**. Ele recebe um snapshot do [módulo de leitura Hall](leitura-hall.md); não acessa GPIO, TIM2, interrupções ou variáveis internas do capturador. Nesta versão há três consultas: velocidade elétrica em rad/s, velocidade mecânica em rad/s e velocidade mecânica em rpm. Ainda não há função de ângulo neste arquivo.

A [documentação de engenharia de tempo e velocidades](https://app.notion.com/p/3e0e56aa8ef981bab553de4d6a971e25) apresenta a relação física entre setores Hall e rotação. Aqui estão as unidades, as condições de uso e as funções do código.

## 1. De onde vêm os números

Uma transição válida entre setores Hall consecutivos representa aproximadamente **60° elétricos**, ou `π/3` radiano elétrico. O TIM2 fornece dois timestamps: o da transição aceita anterior e o da atual. A diferença é `ΔN`, medida em ticks. O snapshot só marca `interval_valid = true` quando há duas transições aceitas que permitem usar essa diferença.

| Símbolo | Campo ou origem | Significado | Unidade |
| --- | --- | --- | --- |
| `ΔN` | `snapshot.interval_ticks` | Número de incrementos do TIM2 entre duas transições aceitas adjacentes | ticks |
| `f_TIM` | `snapshot.timer_tick_hz` | Quantos ticks o contador produz por segundo, calculados na inicialização | ticks/s |
| `Δt` | `ΔN / f_TIM` | Tempo transcorrido entre as duas transições | s |
| `p` | `snapshot.pole_pairs` | Número de pares de polos do motor | pares de polos |
| `ωe` | calculada sob demanda | Módulo da velocidade angular elétrica | rad/s elétricos |
| `ωm` | calculada sob demanda | Módulo da velocidade angular mecânica do eixo | rad/s mecânicos |
| `n` | calculada sob demanda | Módulo da velocidade mecânica | rpm |

Dividir `π/3` pelo tempo `Δt` fornece a velocidade elétrica. Cada volta mecânica contém `p` voltas elétricas; por isso a velocidade mecânica é a elétrica dividida por `p`. Converter rad/s mecânicos para rotações por minuto introduz o fator `60/(2π)`.

$$
\omega_e = \frac{\pi}{3}\frac{f_{TIM}}{\Delta N}
$$

$$
\omega_m = \frac{\omega_e}{p} = \frac{\pi}{3}\frac{f_{TIM}}{p\Delta N}
$$

$$
n = \omega_m\frac{60}{2\pi} = \frac{10 f_{TIM}}{p\Delta N}
$$

As três funções retornam **módulos não negativos**. O campo `snapshot.direction` permite diagnosticar giro direto ou reverso, mas nunca é multiplicado pelas fórmulas. Não se deve deduzir um ângulo mecânico absoluto a partir de um único setor elétrico.

### Exemplo numérico verificável

Para a referência do projeto, `p = 7`, `n = 500 rpm` e `f_TIM = 84 000 000 ticks/s`. Há `6 × 7 × 500 / 60 = 350` transições Hall por segundo, então o intervalo ideal é aproximadamente `2,857 ms` e `ΔN = 240 000 ticks`. As funções devem produzir aproximadamente:

| Consulta | Resultado |
| --- | ---: |
| Elétrica | `366,519 rad/s` |
| Mecânica | `52,360 rad/s` |
| Mecânica | `500 rpm` |

São valores de referência de uma sequência ideal. A montagem real dos sensores pode fazer setores vizinhos terem larguras diferentes; uma velocidade calculada borda a borda pode oscilar mesmo com o eixo a velocidade constante. O código não suaviza nem rejeita automaticamente valores acima de 500 rpm.

## 2. Contrato comum das funções

As três funções recebem os mesmos parâmetros:

| Parâmetro | O que fornecer | Comportamento |
| --- | --- | --- |
| `const HallEncoderSnapshot *sample` | Endereço do snapshot copiado por `HallEncoder_GetSnapshot` | A função apenas lê a estrutura; não a guarda. `NULL` gera status `UNAVAILABLE`. |
| `float *value` | Endereço de um `float` pertencente ao chamador | Recebe o valor na unidade declarada pela função. Se `value` for `NULL`, retorna `UNAVAILABLE`. |

Antes da conta, uma função verifica `stopped`, `interval_valid`, `interval_ticks != 0`, `timer_tick_hz != 0` e `pole_pairs != 0`. Somente depois converte os inteiros para `float` e divide. Não há cálculo de ponto flutuante na ISR.

| `RotorMeasurementStatus` | Significado | Conteúdo de `*value` |
| --- | --- | --- |
| `ROTOR_MEASUREMENT_VALID` | Há intervalo confiável e a velocidade foi calculada | Módulo da velocidade na unidade pedida |
| `ROTOR_MEASUREMENT_STOPPED` | O snapshot declara rotor parado | `0.0f` |
| `ROTOR_MEASUREMENT_UNAVAILABLE` | Falta medida confiável, há parâmetro nulo ou algum divisor seria zero | `0.0f` quando `value` não é nulo |

`STOPPED` e `UNAVAILABLE` fornecem o mesmo número zero por conveniência, mas **não significam a mesma coisa**. Antes da segunda transição válida ou após uma sequência perdida, zero não é uma velocidade medida. O chamador deve verificar o status.

## 3. As três funções públicas

### `RotorMeasurements_ElectricalSpeedRadPerSec(sample, value)`

Calcula `ωe = (π/3) × f_TIM / ΔN`. A saída é um `float` em **radianos elétricos por segundo**. Use-a quando um consumidor precisar da velocidade no referencial elétrico; pares de polos não alteram essa grandeza física, embora o contrato comum ainda confira que a configuração do motor é válida.

### `RotorMeasurements_MechanicalSpeedRadPerSec(sample, value)`

Calcula `ωm = (π/3) × f_TIM / (p × ΔN)`. A saída é um `float` em **radianos mecânicos por segundo**, isto é, velocidade do eixo. Mudar `p` na configuração do motor altera este resultado para o mesmo intervalo elétrico.

### `RotorMeasurements_MechanicalSpeedRpm(sample, value)`

Calcula diretamente `n = 10 × f_TIM / (p × ΔN)`. A saída é um `float` em **rotações mecânicas por minuto**. A função não precisa chamar as outras duas nem fazer conversões intermediárias; executa apenas a consulta solicitada.

As três funções retornam um `RotorMeasurementStatus`. O exemplo abaixo distingue dado medido de parada e de indisponibilidade:

```c
HallEncoderSnapshot sample;
float rpm;

if (HallEncoder_GetSnapshot(&sample)) {
  RotorMeasurementStatus result =
      RotorMeasurements_MechanicalSpeedRpm(&sample, &rpm);

  if (result == ROTOR_MEASUREMENT_VALID) {
    /* rpm contém a velocidade mecânica medida. */
  } else if (result == ROTOR_MEASUREMENT_STOPPED) {
    /* O timeout declarou o rotor parado; rpm é zero. */
  } else {
    /* Ainda não há duas transições confiáveis; rpm é zero por contrato. */
  }
}
```

O chamador escolhe **se e quando** calcular cada grandeza. Se a aplicação não consultar rpm, nenhuma variável de rpm é mantida e nenhuma função de rpm roda em segundo plano. O código conserva ticks inteiros na aquisição e usa `float` apenas durante estas consultas.

## 4. Verificação e limites

O [teste de host](../STM32/hall_angle_estimator/tests/hall_encoder_host_test.c) foi executado com GCC e `-Wall -Wextra -Werror`. Ele conferiu o caso de 240 000 ticks a 84 MHz e 7 pares de polos: `366,519 rad/s` elétricos, `52,360 rad/s` mecânicos e `500 rpm`, dentro das tolerâncias declaradas no teste. Também verificou velocidade reversa não negativa, alteração de intervalo para 400 rpm, retorno `STOPPED` com zero e `UNAVAILABLE` para dados ou ponteiros inválidos. **Todos esses casos passaram.** Os comandos e os testes de sequência estão em [Leitura Hall, seção 7](leitura-hall.md#7-testes-executados-e-limites-da-evidência).

Os builds Release e Debug do STM32CubeIDE compilam `rotor_measurements.c` sem warnings. A precisão real ainda depende da largura dos setores e do clock efetivo medido na placa. O módulo não implementa média de seis setores, filtro de velocidade, PLL nem qualquer cálculo de ângulo; esses comportamentos não devem ser presumidos ao consumir suas APIs.
