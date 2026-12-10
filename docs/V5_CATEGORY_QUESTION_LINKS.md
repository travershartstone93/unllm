# V5 Guided category questions

Guided can offer an existing file question after the user confirms an application category. Start the widget with a pinned catalog, the original request, the question registry, and a separately pinned relationship file.

```sh
v5-spec-builder --catalog "$package" --catalog-pin "$generation" \
  --category-question-links "$links" --category-question-links-pin "$links_sha256" \
  --request-text "$request" "$registry"
```

Choose the file-to-file task, browse for an application category, and select **Use this category**. The file field menu puts applicable, unanswered linked questions first. Asking a question still requires choosing a cited clause. The user's answer and any source confirmation follow the ordinary review flow.

## Relationship file

The object has these fields. Every name and digest is a JSON string. Additional fields are rejected.

| Field | Meaning |
|---|---|
| `schema` | `unllm.category-question-links/1` |
| `generation_sha256` | SHA-256 of the exact catalog manifest bytes |
| `question_registry_sha256` | SHA-256 of the exact question registry bytes |
| `review` | Object with `file`, a basename next to the relationship file, and `sha256`, the digest of the review file bytes |
| `links` | Array of at most 256 reviewed link objects |

Each link object has `category_id`, `question_id`, `descriptor_sha256`, `member`, and `evidence`. The category must be an `application/` node containing the named row member. The question ID and canonical digest must match the descriptor for a `unllm.semantic-task/1` file field in the pinned registry.

The `member` object has six fields. The `view`, `provider_id`, `binding_id`, and `logical_id` match the qualified category projection row. The `binding_sha256` and `contract_sha256` come from that same row. Use the projected contract hash here. The browser's display record also carries a separate canonical digest.

The `evidence` object copies the exact `independent` and `integration` references from the member contract's qualification. For the compatibility view these references resolve from the package root. For the opt-in view they resolve from the embedded contract directory. The consumer checks manifest file hashes and any named JSON anchors.

## Review file

The object has `schema` equal to `unllm.category-question-review/1`, the same `generation_sha256` and `question_registry_sha256`, a `scope` of `catalog-review` or `consumer-fixture`, and a `findings` array. A finding has a `link_sha256` and a nonempty `rationale`. Each link needs exactly one matching finding. A reviewed catalog finding explains the relationship between that member and the question's field using the pinned evidence. The caller supplies the expected relationship digest from review. The consumer verifies that the pinned records agree. An independent reviewer is responsible for the rationale.

Descriptor and link digests use the project's canonical JSON serialization with no final newline. Review, registry, manifest and relationship file pins hash the verbatim file bytes. Consumer fixtures use `scope: "consumer-fixture"` and the widget labels them as test data.

A mismatched file, generation, registry, descriptor, category member or evidence reference makes the complete relationship file unavailable for guidance. The catalog remains browsable when its own verification passes. Category context belongs to the open draft session. Switching categories replaces it, and **Custom** and **Not sure** clear it. Context never fills in a field, closes a source clause or grants approval.
