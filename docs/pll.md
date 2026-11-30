# Estimador de ângulo por PLL

O leitor Hall captura a hora de cada borda e publica os setores da transição e os diagnósticos. O PLL usa essas informações para estimar a trajetória entre bordas. A saída distingue posição aproximada no setor, seguimento contínuo e estimativa vencida. Leia também [Aquisição Hall](leitura-hall.md), [Cálculos de velocidade](calculos-rotor.md) e a [decisão de engenharia](https://app.notion.com/p/3e1e56aa8ef981739ac1ff9f122ad5d6).

## Como o código se organiza

| Arquivo em `Modules/HallPll` | Papel |
| --- | --- |
| `Src/hall_pll.c` | Valida calibração, recebe snapshots Hall, propaga a trajetória, processa bordas, supervisiona o seguimento e publica resultados. |
| `Src/hall_pll_stm32.c` | Inicializa leitor, PLL e TIM7. A interrupção do TIM7 sinaliza trabalho, e o laço principal executa o cálculo. Também adapta logs opcionais ao terminal SWO. |
| `Src/hall_pll_log.c` | Fila limitada e formatação de logs. Compilado apenas quando habilitado. |
| `Inc` | APIs e configurações públicas. |

A interrupção do TIM2 continua capturando e validando sinais sem ponto flutuante ou saída de texto. O TIM7 gera um evento a cada 100 µs e tem prioridade inferior à do TIM2. A flag atômica do TIM7 permite acordar o laço principal com `WFE` sem esperar em polling e sem executar uma sequência atrasada de cálculos. Quando a tarefa roda, ela lê o snapshot Hall e depois o contador TIM2. Assim, o estado lido não contém uma borda futura em relação à contagem adotada.

O núcleo usa diferenças de ticks antes de converter para segundos. Ele avança fase e frequência, guarda o trecho anterior num anel de quatro posições e consulta o trecho que cobre a borda. Durante o seguimento, aplica a nova correção após propagar até o instante atual. O hot path usa `float`, sem trigonometria. A consulta mecânica e as consultas temporais só são calculadas quando chamadas.

## Configuração e uso

A aplicação chama `HallPll_Start(hall, pll)` uma vez, em foreground, após clocks, GPIO e TIM2. Ambos os ponteiros são obrigatórios. O primeiro descreve sequência e pares de polos como no leitor Hall. O segundo fornece:

| Campo obrigatório | Significado |
| --- | --- |
| `forward_rad[6]` | Fronteiras elétricas em rad [0, 2π). O índice i é a entrada do setor i no giro direto. A lista cresce ao longo da volta e pode cruzar zero. |
| `max_electrical_rad_s` | Limite positivo até 2.000 rad/s elétricos. A configuração nominal usa 500 rad/s. |
| `reject_rad` | Diferença máxima aceita na borda, de 5° inclusive a 30° exclusive, em rad. Precisa ser menor que a metade de cada setor. O protótipo usa 25°. |
| `max_prediction_ms` | Limite de extrapolação de 1 a 1.000 ms. O protótipo usa 300 ms. |
| `relative_sectors_calibrated`, `absolute_zero_calibrated` | Indicadores independentes consultados por diagnóstico. A configuração nominal deixa ambos em `false`. Calibrar larguras relativas não determina o zero elétrico absoluto. |

A função retorna `HALL_PLL_OK` ou um código crítico. Em falha, o depurador pode consultar `hall_pll_fatal_code` mesmo com logs desativados. O firmware atual mantém o laço em repouso, com o serviço de diagnóstico disponível quando habilitado. Para integração, encerre qualquer uso da estimativa quando essa variável for diferente de zero.

`HallPll_Service()` é chamada sem argumentos no laço principal antes de `__WFE()`. Processa uma notificação pendente. Em falha crítica de execução, desliga o TIM7 e grava o mesmo código na variável fatal. O módulo assume a árvore de clock fixa depois da inicialização. Mudança da base publicada pelo leitor é condição de falha.

Para usar o núcleo com outro escalonador ou em software de verificação, chame `HallPll_Init(config, hall, now)` uma vez e `HallPll_Update(hall, now)` a 10 kHz, sempre de um único contexto escritor. Os ponteiros de configuração e observação são obrigatórios e `now` é um tick TIM2 de 32 bits. As funções inicializam ou atualizam o estado de memória. `Update` retorna código diferente de zero apenas quando a atualização periódica deve parar. Falhas recuperáveis ficam em `snapshot.code`.

| Consulta | Contrato |
| --- | --- |
| `HallPll_GetSnapshot(now, out)` | Copia ângulo elétrico em rad, velocidade em rad/s elétricos e validade em `out`. Use um tick atual do TIM2. Aceita foreground ou interrupção que preempta o escritor. Ponteiro nulo é ignorado. |
| `HallPll_GetDiagnostics(out)` | Em foreground, copia modo, código, timestamps, setor e indicadores de calibração. Em `SECTOR_ONLY`, expõe o centro e a meia largura do setor. Ponteiro nulo é ignorado. |
| `HallPll_ElectricalAt(tick, rad)` | Em foreground, consulta o ângulo elétrico no tick TIM2 informado. Retorna `false` sem escrever quando falta seguimento, histórico, prazo, horizonte de até 200 µs ou destino válido. |
| `HallPll_MechanicalRelative(now, rad)` | Em foreground, usa o tick atual e calcula a posição relativa em rad mecânicos [0, 2π). Retorna `false` sem escrever quando a estimativa venceu, falta seguimento ou o destino é nulo. A origem é reiniciada em cada aquisição. |
| `HallPll_ValidateForwardTable(config, edge)` | Valida uma tabela de seis fronteiras com o limite residual da configuração. Retorna `false` para ponteiros nulos, ângulos, larguras ou ordem incompatíveis. A validação não altera a configuração. |

A velocidade é a derivada do ângulo elétrico, expressa em rad/s elétricos. Uma volta elétrica equivale a 2π rad. Para obter rad/s mecânicos, divida pelo número de pares de polos. O PLL acompanha a sequência direta configurada e invalida a saída se observar giro inverso. Se precisar consultar o sentido, use `HallEncoder_GetDirection(&hall_snapshot)`. A consulta deriva o sentido dos setores capturados e retorna desconhecido sem uma transição válida.

```c
HallPllSnapshot rotor;
HallPll_GetSnapshot(TIM2->CNT, &rotor);
if (rotor.valid) {
  /* electrical_rad and electrical_rad_s describe the current trajectory. */
}
```

A validade indica seguimento e prazo. A integração que exigir referência física ao eixo do motor deve verificar separadamente se o zero absoluto foi calibrado.

## Calibração relativa opcional

Compile com `HALL_PLL_ENABLE_CALIBRATION=1` e inclua `hall_pll_calibration.h`. O padrão 0 exclui código e memória. Mesmo habilitado, o recurso não tem chamada automática no PLL, no laço principal ou nas interrupções. Uma aplicação de calibração chama a rotina explicitamente em foreground.

| API | Contrato |
| --- | --- |
| `HallCal_Start(directions, timeout_ticks, hall, now)` | Abre uma sessão. Selecione `HALL_CAL_FORWARD`, `HALL_CAL_REVERSE` ou ambos. Passe prazo de 1 a INT32_MAX ticks, snapshot Hall válido com frequência conhecida e tick atual do TIM2. Uma sessão ativa ou parâmetros inválidos retornam 161 e preservam o estado. |
| `HallCal_Poll(hall, now)` | Fornece novo snapshot e tick atual, antes que duas bordas se acumulem entre leituras. Uma chamada fora da sessão não faz trabalho. O relógio deve ser o mesmo da inicialização. |
| `HallCal_GetProgress(out)` | Copia estado, sentidos solicitados e prontos, voltas aceitas, janelas rejeitadas e códigos de falha e de última rejeição. Ponteiro nulo é ignorado. |
| `HallCal_GetCandidate(out)` | Copia as tabelas em rad quando todos os sentidos pedidos estiverem prontos. Retorna `false` sem escrever se o destino for nulo ou a sessão ainda não tiver terminado com sucesso. |
| `HallCal_PrepareConfig(candidate, config)` | Copia a tabela direta validada a uma configuração do chamador para uma futura inicialização do PLL. Retorna 165 sem modificar a configuração se o candidato não tiver a tabela direta ou for incompatível. O sucesso marca geometria relativa e limpa a marca de zero absoluto, pois a nova origem é convencional. A configuração ativa não muda. |

A primeira borda estabelece a referência. Seis intervalos válidos compõem uma volta elétrica. A rotina acumula oito voltas seguidas por sentido. Ela rejeita a janela incompleta se o intervalo divergir dos timestamps, houver perda de captura, giro mudar de sentido ou a coleta parar. Também rejeita se a diferença entre o maior e o menor período exceder 2% do menor, ou se a largura normalizada de um setor variar mais de 1° elétrico. O prazo limita as novas tentativas. Para pedir os dois sentidos, gire em um deles até que a tabela fique disponível, depois use o outro. A fronteira entre os setores 5 e 0 define 0 rad em cada tabela.

Tempo é proporcional a ângulo apenas sob velocidade aproximadamente constante. Ondulação sincronizada com o setor pode dar uma tabela repetível e enviesada. O futuro ensaio deve medir esse erro com referência angular independente e ajustar os limiares. A tabela reversa fica disponível para análise. O PLL atual utiliza somente a direta.

## Diagnóstico opcional

Defina `HALL_PLL_LOG_LEVEL` no compilador. Os níveis cumulativos são 0 (desligado), 1 (Critical), 2 (Warning), 3 (Info 1) e 4 (Info 2). No nível 0, chamadas, argumentos, fila, formatação e transporte são eliminados pelo pré-processador. Os códigos na estrutura de estado continuam sendo dados funcionais da supervisão.

O nível 3 publica mudanças de estado e o resíduo de fase em milirradianos. No nível 4, chame `HallPll_LogSetDetails(mask)` em foreground. A máscara inicial é zero. Combine `HALL_PLL_DETAIL_RESIDUAL`, `HALL_PLL_DETAIL_SPEED` e `HALL_PLL_DETAIL_GAIN` para selecionar os valores intermediários. Bits desconhecidos geram aviso e são ignorados. Os valores de velocidade medida e frequência natural usam milirradianos por segundo.

O adaptador configura PB3 como TRACESWO apenas nos builds com logs e usa ITM porta 0 com a sessão SWV/SWO do depurador habilitada. Configure o clock do núcleo em 168 MHz no projeto atual. A linha começa pelo código, por exemplo `100 INFO1 tick=8400 mode=1`. O serviço transmite em blocos de até oito caracteres e não espera se a porta estiver indisponível. `HallPll_LogDrain(write)` pode encaminhar uma linha para outro terminal em foreground. O callback recebe o ponteiro e o comprimento durante a chamada, retorna `true` se aceitou a linha inteira e `false` para mantê-la na fila. Configure o transporte para retornar imediatamente. A fila usa oito registros e pode perder mensagens sob carga. Níveis habilitados adicionam custo ao laço, mesmo com o transporte desconectado. Saída em arquivo fica para outra etapa.

| Código hex | Y · módulo | X · origem | X · condição | Nível e significado | Primeira ação |
| --- | --- | --- | --- | --- | --- |
| 100 | 1 PLL | 0 geral | 0 informativo | Info 1/2 · estado ou valor | Conferir o campo e o tick. |
| 111 | 1 PLL | 1 início | 1 configuração | Critical · configuração PLL inválida | Conferir tabelas, largura de setor, limites e clock. |
| 112 | 1 PLL | 1 início | 2 aquisição | Critical · leitor Hall indisponível | Conferir inicialização TIM2 e configuração Hall. |
| 113 | 1 PLL | 1 início | 3 agendamento | Critical · clock do TIM7 incompatível | Conferir divisor APB1 e período. |
| 121 | 1 PLL | 2 captura | 1 observação | Warning · Hall rejeitado ou observação incoerente | Ler contadores Hall e conferir os sinais. |
| 122 | 1 PLL | 2 captura | 2 perda | Warning · mais de uma borda nova no snapshot | Medir cadência da tarefa e taxa de bordas. |
| 123 | 1 PLL | 2 captura | 3 atraso | Warning · captura fora do prazo ou histórico | Medir da captura à adoção pelo PLL. |
| 124 | 1 PLL | 2 captura | 4 reversão | Warning · giro inverso ou mudança de sentido | Conferir se o perfil prevê reversão. |
| 131 | 1 PLL | 3 estimação | 1 resíduo | Warning · erro de fase acima do limite | Conferir calibração e a referência de fase. |
| 132 | 1 PLL | 3 estimação | 2 velocidade | Warning · velocidade fora do limite ou incoerente | Conferir intervalo, aceleração e limites. |
| 133 | 1 PLL | 3 estimação | 3 idade | Warning · janela de extrapolação venceu | Conferir perda de bordas ou desaceleração. |
| 141 | 1 PLL | 4 tempo | 1 prazo | Warning · intervalo de serviço superior a 200 µs | Medir bloqueios e prioridades. |
| 142 | 1 PLL | 4 tempo | 2 base | Critical · snapshot ausente ou base publicada mudou | Conferir clock, leitor e ordem de inicialização. |
| 151 | 1 PLL | 5 logs | 1 máscara | Warning · detalhe não suportado | Usar os bits publicados para o nível escolhido. |
| 161 | 1 PLL | 6 calibração | 1 solicitação | Warning · parâmetros inválidos ou sessão ativa | Conferir máscara, timer e prazo. |
| 162 | 1 PLL | 6 calibração | 2 captura | Warning · dados da janela incoerentes ou base indisponível | Conferir bordas perdidas, sequência, clock e cadência de leitura. |
| 163 | 1 PLL | 6 calibração | 3 estabilidade | Warning · janela fora dos limites de período ou largura | Estabilizar o giro e repetir a janela. |
| 164 | 1 PLL | 6 calibração | 4 prazo | Warning · sessão venceu sem completar o pedido | Conferir o último motivo de rejeição e o tempo para cada sentido. |
| 165 | 1 PLL | 6 calibração | 5 tabela | Warning · tabela direta ausente ou incompatível com o PLL | Conferir disponibilidade, larguras e limite de resíduo. |

## Verificação de software

`tests/hall_pll_host_test.c` é independente do simulador. Compile com GCC C11, incluindo `Modules/HallEncoder/Inc` e `Modules/HallPll/Inc`, junto com `hall_pll.c` e `hall_pll_log.c`. Execute com níveis 0 e 4. A verificação cobre calibração inválida, passagem por zero do contador, partida, seis correções para lock, leitura histórica, continuidade com borda antecipada, giro inverso rejeitado e retorno ao giro direto, perda, sobrecaptura, expiração, atraso de serviço e retorno crítico. No nível 4 também verifica o aviso de máscara inválida.

O leitor Hall foi verificado separadamente com perfil de ISR ligado e desligado. O GNU Tools for STM32 vinculou o firmware completo para Cortex-M4F nos perfis Debug (`-O0`) e Release (`-Os`), além de Release com Info 2. O ELF padrão não contém símbolos do logger. Os testes não carregam firmware no SimNodus nem em hardware. Ciclos, precisão angular, efeitos elétricos e eficiência energética continuam dependendo de ensaio.


`tests/hall_calibration_host_test.c` exercita tabelas diferentes por sentido, wrap do contador, variação de período e largura, perda de borda, prazo e preparo explícito da configuração. Foi compilado com `HALL_PLL_ENABLE_CALIBRATION=1`. O objeto STM32 com a opção desligada não contém código nem estado da calibração.
