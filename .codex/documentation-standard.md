# Documentation Standard

## Purpose

This standard defines where project knowledge belongs and how it should be maintained. The goal is to keep code documentation practical and engineering documentation rigorous without duplicating the same material across GitHub and Notion.

## Language

- GitHub code documentation under `docs/` must be written in Portuguese.
- Notion engineering documentation must be written in Portuguese.
- Structural repository files and files under `.codex/`, including this standard, must be written in English.

## GitHub: Code Documentation

GitHub documentation explains the implementation as it exists in the repository. It should help a reader understand the code without reproducing every line or turning documentation into a fixed checklist.

Document, when useful:

- the responsibility of relevant functions or groups of functions;
- how important source components interact;
- data flow through Hall acquisition, state interpretation, estimation, and outputs;
- code-level behavior that is not immediately evident from the implementation;
- organization or execution details needed to understand or maintain the code.

Keep this documentation simple, necessary, objective, and organized. Do not require sections such as public interface, limitations, precautions, or usage examples unless the actual code warrants them.

For a module with real-time behavior, explain the path from hardware event to published result. State who owns and updates shared data, when a value becomes valid or stale, and the units exposed by each interface. Describe work done on every event separately from calculations performed only when a caller requests them. Show a small usage example only when it resolves a real ambiguity. Do not present planned APIs or behavior as implemented code.

For every public function, explain its purpose, each parameter and unit, whether a value is required or defaults when omitted, the context in which it may be called, the returned status or value, and how the caller should handle unavailable data. Use an example when it makes initialization or status handling clearer. Explain private helpers by their role in the flow; give the interrupt path more detail because ordering and timing determine correctness.

Record validation evidence in code documentation: test command and environment, cases exercised, observed pass or failure, and limits of simulation. Keep build success separate from on-target electrical and timing verification. If a feature is selected by a compile-time switch, state its default, how to enable it, and whether disabled code still executes or initializes hardware.

### Organization of `docs/`

Store code documentation in `docs/` and organize it dynamically according to the project's current needs.

- Do not force all documentation into a single file.
- Do not create a dedicated document for every `.c` or `.h` file by default.
- Split a document when distinct concepts become difficult to navigate together.
- Merge or avoid documents when separation would create small, repetitive, or low-value files.
- Choose filenames and structure based on stable code concepts, not an arbitrary template.

For example, Hall reading, angle estimation, and the PLL may eventually justify separate documents, but only when their implementation complexity makes that separation useful.

## Notion: Engineering Documentation

Notion is the source for the engineering rationale behind the project. Its content must be objective, standardized, well organized, and specific to `hall-pll-angle-estimator`.

Document, as applicable:

- the engineering logic of Hall sensor reading and transition interpretation;
- valid Hall states, sequence assumptions, and direction determination;
- the reasoning, equations, inputs, outputs, and behavior of the PLL;
- mechanical- and electrical-angle estimation;
- speed-estimation methods;
- assumptions, trade-offs, and design decisions;
- validation criteria and engineering conclusions.

When an algorithm such as the PLL is implemented or materially changed, Notion must explain what it does, how it works, and the engineering reasoning behind it. GitHub may contain a simple reference to the corresponding Notion material instead of duplicating that explanation.

Keep confirmed device facts, selected design choices, illustrative calculations, and settings awaiting physical validation visibly distinct. An unresolved parameter belongs next to the condition or measurement that will determine it; do not scatter unanswered questions through an otherwise stable engineering explanation.

## Readability and Technical Notation

Apply these rules to every project document, in Notion and in `docs/`:

- Write for a reader who has not seen the task conversation. Describe the system and its behavior as lasting engineering knowledge, not as reminders about approvals or current work status.
- Introduce a concept before its abbreviation, register field, or symbol. Define every equation variable and its unit near the first equation that uses it. Distinguish an illustrative value from a measured project value.
- Show the reasoning between equations and configuration choices. Explain what each hardware setting does before listing register fields or numerical values.
- Use short paragraphs and descriptive headings. Split documents by coherent topic when that improves navigation; link related pages instead of repeating long passages.
- Give each table column one clear purpose. Put a decision and its rationale in prose near the comparison table instead of hiding them in mixed-purpose cells.
- Cite sources near the claims they support. Identify a manual or application note by its name and purpose before using its abbreviation, and distinguish verified device facts from proposals requiring measurement.
- Review the rendered result for legible equations, tables, links, spacing, and heading hierarchy, in addition to checking the source text.

The Notion page [Medição de tempo e velocidades elétrica e mecânica](https://app.notion.com/p/3e0e56aa8ef981bab553de4d6a971e25) is a reference for the level of explanation: it introduces the measurement, defines symbols and units, derives each result, labels examples, and then discusses limits. Follow that progression where it helps; do not copy its sections into documents about different topics.

### Practical writing sequence

1. Identify what the reader needs to understand or do, then remove task-chat reminders and unrelated implementation detail.
2. Explain the physical or software mechanism in plain language before register names, equations, or API signatures.
3. Define each quantity, direction convention, unit, and validity condition before using it in a calculation or interface. Show intermediate reasoning and check numerical examples against the formulas.
4. Put one comparison purpose in each table; keep cells short, and explain the resulting choice in nearby prose.
5. Read the document from beginning to end as someone unfamiliar with the conversation. Check that headings guide the reader, paragraphs stay focused, acronyms are introduced, and references support specific claims.

## Separation of Responsibilities

Use the following boundary:

- Notion answers: **Why was this engineering approach chosen, and how does the underlying method work?**
- GitHub `docs/` answers: **How is the current code organized, what do its relevant functions do, and how do they interact?**

Small overlaps are acceptable when they provide necessary context, but avoid maintaining duplicate explanations that can diverge.

## Missing Engineering Decisions

If implementation work requires an engineering decision that is not documented, do not introduce the decision as an unstated assumption.

Instead:

1. identify the missing decision clearly;
2. state why it affects the implementation;
3. request clarification or explicitly record the agreed decision in Notion;
4. proceed only with assumptions that have been made visible and accepted when the decision is material.

## Documentation Quality Review

Before completing a task that changes documentation, verify that:

- the content is in the correct location and language;
- GitHub documentation describes code rather than replacing engineering rationale;
- Notion documentation captures new or changed engineering logic;
- the structure fits the current project rather than a rigid file template;
- the writing is concise, accurate, and free of unnecessary repetition;
- links and references remain valid;
- documentation agrees with the reviewed implementation.
