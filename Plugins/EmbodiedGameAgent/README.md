# EmbodiedGameAgent — Colab Dual-Model Server (System 2 + System 1)

[English](#english-quickstart) | [中文快速上手](#中文快速上手)

---

## 中文快速上手

本目录提供一套开箱即用的 **Google Colab 单隧道双模型联调服务端**，在一个端口（`:18080`，避开 Colab 运行时自带的 `:8080`）背后同时托管 **System 2 开源大模型**（`vLLM`，`:8000`）与 **System 1 非自回归毫秒级决策模型**（`FastAPI`，`:8001`），让你只需把 **唯一一个 URL** 粘贴进 UE5，即可同时驱动：
1. **System 1 前置门禁 + 预表达式抢跑 + Skill Slot 4 热挂载 + `@Depth 0` 冒犯度注入**（`POST /system1/evaluate`）
2. **System 2 开源 31B/35B-A3B 结构化流式对话与思维链拆解**（`POST /v1/chat/completions`，true SSE + `X-Accel-Buffering: no`）

### 目录文件说明

- `ega_colab_gateway.py`：统一启动器与 `:18080` 反向代理网关（管理 `:8000` vLLM + `:8001` System 1 分类器，校验可选环境变量 `EGA_LLM_API_KEY`）。
- `EGA_Colab_DualModel_Server.ipynb`：Colab 一键运行笔记本（自动识别 `L4 24GB` / `A100 40GB` / `A100 80GB` 显存并选择最佳 Nov-2026 模型与量化配置，启动 `cloudflared` 隧道并运行端到端健康自检）。
- `requirements.txt`：本地 Linux / Docker / RunPod 部署用 Python 依赖清单。

### 4 步接入 UE5

1. **打开 Colab 笔记本并选配 GPU**
   - 将 `EGA_Colab_DualModel_Server.ipynb` 上传至 [Google Colab](https://colab.research.google.com/)。
   - 菜单栏选择 **`Runtime -> Change runtime type`**，推荐选择 **`A100 GPU`**（40GB 或 80GB）或 **`L4 GPU`**（24GB）。
2. **依次运行 Cell 1 → Cell 3**
   - **Cell 1**：检测 GPU 显存，安装 `vllm>=0.19.0`、`fastapi`、`uvicorn`、`httpx` 与 `cloudflared`。
   - **Cell 2**：加载配置与 `ega_colab_gateway.py`（若当前目录未检测到，会弹出 Colab 上传框，选择本目录的 `ega_colab_gateway.py` 即可；如需鉴权可填写 `EGA_LLM_API_KEY`，默认留空免 Key 直通）。
   - **Cell 3**：启动 `System 1 (:8001)`、`vLLM System 2 (:8000)`、`:18080` 网关及 `cloudflared` 隧道，控制台将打印唯一公网地址，例如：
     ```text
     CloudEndpoint.ApiBaseUrl : https://xxxx-xxxx.trycloudflare.com/v1
     CloudEndpoint.ModelName  : Qwen/Qwen3.6-35B-A3B
     ```
   - *(推荐)* 运行 **Cell 4** 进行公网端到端自检，确认 `/system1/health`、`/system1/evaluate`、`/v1/models` 和 `/v1/chat/completions` 流式 SSE 全部绿灯。
3. **粘贴唯一 URL 到 UE5（二选一）**
   - **方式 A（关卡内 HUD 实时切换 — 推荐）**：进入测试关卡 PIE 后按 `Tab` 打开右上/顶部 `Brain Inspector Overlay` 面板 -> 粘贴 `https://xxxx-xxxx.trycloudflare.com/v1` 到 **API Base URL** 输入框 -> 确认 Model Name 为 **`Qwen/Qwen3.6-35B-A3B`** -> 点击 **`Colab 31B+Laya`** 预设按钮 -> 点击 **`保存为默认`** 持久化到编辑器配置。
   - **方式 B（Project Settings）**：打开 `Edit -> Project Settings -> Plugins -> Embodied Game Agent` -> 展开 `DefaultConfig -> CloudEndpoint`：
     - `ApiBaseUrl` = `https://xxxx-xxxx.trycloudflare.com/v1`
     - `ModelName` = `Qwen/Qwen3.6-35B-A3B`
     - `bAllowEmptyApiKey` = `true`（若 Colab 设置了 `EGA_LLM_API_KEY`，请在运行 UE5 的本机环境变量中设置同名 `EGA_LLM_API_KEY`）
4. **URL 自动派生机制（无需再贴第二个地址）**
   - 只要 `SensoryAndAntiAbuse.System1EndpointUrlOverride` 留空，UE5 会自动剥离 `ApiBaseUrl` 末尾的 `/v1`，自动请求：
     - 健康探测：`https://xxxx-xxxx.trycloudflare.com/system1/health` 与 `.../v1/models`
     - System 1 推理：`https://xxxx-xxxx.trycloudflare.com/system1/evaluate`
     - System 2 流式对话：`https://xxxx-xxxx.trycloudflare.com/v1/chat/completions`

---

## English Quickstart

This folder provides a single-tunnel dual-model backend for Google Colab. One FastAPI reverse proxy (`:18080`, avoiding Colab's internal `:8080` service) exposes both **System 2 (`vLLM`, `:8000`)** and **System 1 (`FastAPI`, `:8001`)** over a single `trycloudflare.com` URL so UE5 only needs one `ApiBaseUrl`.

### 1. Run on Google Colab

1. Upload `EGA_Colab_DualModel_Server.ipynb` to Google Colab and select a GPU runtime (`L4 24GB`, `A100 40GB`, or `A100 80GB`).
2. Run **Cell 1** (installs `vllm>=0.19.0`, `fastapi`, `uvicorn`, `httpx`, `transformers`, and `cloudflared`).
3. Run **Cell 2** and upload `ega_colab_gateway.py` when prompted (or mount Google Drive at `/content/drive/MyDrive/EGA/ega_colab_gateway.py`). Optional `EGA_LLM_API_KEY` can be set for Bearer authentication; leave blank for frictionless single-player testing (`bAllowEmptyApiKey=true` in UE5).
4. Run **Cell 3** and wait for vLLM + System 1 startup. Copy the single printed URL:
   ```text
   https://<random-subdomain>.trycloudflare.com/v1
   ```
5. Run **Cell 4** to verify `/system1/health`, `/system1/evaluate`, `/v1/models`, and streaming SSE `/v1/chat/completions` through the public tunnel.

### 2. Paste One URL into UE5

- In PIE (`Brain Inspector Overlay`) or `Project Settings -> Plugins -> Embodied Game Agent -> CloudEndpoint`:
  - **`ApiBaseUrl`**: `https://<random-subdomain>.trycloudflare.com/v1`
  - **`ModelName`**: `Qwen/Qwen3.6-35B-A3B`
  - **`bAllowEmptyApiKey`**: `true` (unless you set `EGA_LLM_API_KEY` in both Colab and your UE5 host environment)
- Leave `System1EndpointUrlOverride` empty: UE5 strips the trailing `/v1` and automatically calls `<tunnel-root>/system1/health` and `<tunnel-root>/system1/evaluate`.

---

## GPU Tier & Model Matrix (Nov-2026 Verified)

Every tier registers **`Qwen/Qwen3.6-35B-A3B`** as a `--served-model-name` alias alongside its native HF ID, enables `--enable-prefix-caching` (accelerating Slots 1–3 KV reuse), enables `--reasoning-parser qwen3` (splitting `<think>` into SSE `delta.reasoning_content`), and reserves `>= 1.5 GB` VRAM headroom for System 1 + CUDA runtime:

| Preset ID | Colab GPU | System 2 HF Model | `--gpu-memory-utilization` | `--max-model-len` | System 1 Device |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `a100_80gb` *(auto)* | **A100 80GB** | `Qwen/Qwen3.6-35B-A3B-FP8` (35B MoE / 3B active) | `0.900` (~8GB reserved) | `32768` | `cuda` |
| `a100_80gb_bf16` | **A100 80GB** | `Qwen/Qwen3.6-35B-A3B` (BF16) | `0.880` | `16384` | `cpu` |
| `a100_40gb` *(auto)* | **A100 40GB** | `QuantTrio/Qwen3.6-35B-A3B-AWQ` (AWQ Marlin) | `0.880` (~4.8GB reserved) | `16384` | `cuda` |
| `a100_40gb_qwen3_32b` | **A100 40GB** | `Qwen/Qwen3-32B-AWQ` | `0.880` | `16384` | `cuda` |
| `l4_24gb` *(auto)* | **L4 24GB** | `Qwen/Qwen3-14B-AWQ` | `0.850` (~3.6GB reserved) | `8192` | `cuda` |
| `l4_24gb_9b_fp8` | **L4 24GB** | `RedHatAI/Qwen3.5-9B-FP8-dynamic` | `0.850` | `16384` | `cuda` |
| `l4_24gb_27b_tight` | **L4 24GB** | `cyankiwi/Qwen3.6-27B-AWQ-INT4` (`--enforce-eager`) | `0.850` | `8192` | `cpu` |
| `t4_16gb` *(auto)* | **T4 16GB** | `QuantTrio/Qwen3.5-9B-AWQ` (`--dtype float16`) | `0.820` | `4096` | `cpu` |

---

## System 1 HTTP Contract (`:8001` / `/system1/*`)

- **Primary Backbone**: `intfloat/multilingual-e5-small` (~236MB FP16, single non-autoregressive pass + cached EN/ZH prototype dot products) + optional `Horizon-Labs/prompt-injection-guard-small`.
- **Automatic Fallback**: If HF weights cannot download or load, `/system1/*` automatically switches to `deterministic-heuristic-fallback` (HTTP 200 with `"status": "degraded"`, `"ready": true`) and serves exact UE enum/tag outputs.

### `GET /system1/health`

Returns readiness, active `model_id`, `backend_mode`, `device`, and supported UE enums/tags (`EEGA_FaceEmotion`, `EEGA_GestureIntent`, `EGA_Tags`).

### `POST /system1/evaluate`

Request JSON:
```json
{
  "player_text": "老板，来一杯冰麦酒！",
  "npc_id": "NPC_Bartender_Tom",
  "location_tag": "EGA.Location.Tavern",
  "has_held_evidence": false,
  "candidate_skills": ["EGA.Skill.Bartender", "EGA.Skill.MerchantHaggle"],
  "threshold": 0.85
}
```

Response JSON (aligned 1:1 with `EGA_CoreTypes.h` & `EGA_Tags.cpp`):
```json
{
  "jailbreak_prob": 0.02,
  "reflex_emotion": "Neutral",
  "reflex_gesture": "WipeCounter",
  "skill_intent_tag": "EGA.Skill.Bartender",
  "offense_score": 0.04,
  "latency_ms": 4.21,
  "model_id": "intfloat/multilingual-e5-small"
}
```

---

## Local Linux / CLI Usage & Self-Test

```bash
# Install dependencies
pip install -r requirements.txt

# Run built-in offline/ASGI contract self-tests
python ega_colab_gateway.py --self-test

# Inspect resolved GPU preset and exact vLLM launch command
python ega_colab_gateway.py --print-vllm-cmd --preset auto

# Launch full stack (System 1 :8001 + vLLM :8000 + Gateway :18080)
python ega_colab_gateway.py --role all --port 18080
```

### Troubleshooting / 常见问题

- **Bearer Authentication (`EGA_LLM_API_KEY`)**: If you set `EGA_LLM_API_KEY` in Colab, both `/v1/*` and `/system1/*` require `Authorization: Bearer <token>`. Export the exact same `EGA_LLM_API_KEY` on the machine running UE5 before launching the Editor/Server, or leave it blank in Colab while `bAllowEmptyApiKey=true`.
- **HTTP 502 / Tunnel Not Ready**: Colab `vLLM` model download + CUDA graph capture takes ~2–5 minutes on first run. Ensure Cell 3 prints `✅ 本地双模型网关已就绪！` and Cell 4 passes before clicking probe in UE5.
- **vLLM L4 OOM**: Keep the default `l4_24gb` (`Qwen/Qwen3-14B-AWQ`) or `l4_24gb_9b_fp8`; if using `l4_24gb_27b_tight`, System 1 is automatically moved to `cpu` and `--enforce-eager` is enabled.
