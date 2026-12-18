package main

import (
	"encoding/json"
	"fmt"
	"net/http"
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"strings"
	"time"
)

// ── gpg helpers ─────────────────────────────────────────────────

func gpgHome() string {
	if h := os.Getenv("GNUPGHOME"); h != "" {
		return h
	}
	return "/var/lib/aptly/gnupg"
}

func runGPG(args ...string) (string, error) {
	home := gpgHome()
	// gpg не создаёт homedir сам (Fatal: directory does not exist)
	if err := os.MkdirAll(home, 0o700); err != nil {
		return "", fmt.Errorf("gpg homedir: %w", err)
	}
	args = append([]string{"--homedir", home, "--batch", "--yes"}, args...)
	cmd := exec.Command("gpg", args...)
	out, err := cmd.CombinedOutput()
	if err != nil {
		msg := strings.TrimSpace(string(out))
		if msg == "" {
			msg = err.Error()
		}
		return msg, fmt.Errorf("gpg: %s", msg)
	}
	return string(out), nil
}

// GpgKey — секретный ключ подписи в keyring'е aptly.
type GpgKey struct {
	KeyID       string   `json:"keyId"`
	Fingerprint string   `json:"fingerprint"`
	UserIDs     []string `json:"userIds"`
	Bits        string   `json:"bits"`
	CreatedAt   string   `json:"createdAt"`
}

// parseSecretKeys разбирает вывод `gpg --with-colons --list-secret-keys`.
// Формат colon-строк: тип:валидность:длина:алго:keyid:создан:…
func parseSecretKeys(output string) []GpgKey {
	var keys []GpgKey
	var cur *GpgKey
	for _, line := range strings.Split(output, "\n") {
		parts := strings.Split(line, ":")
		if len(parts) < 10 {
			continue
		}
		switch parts[0] {
		case "sec":
			keys = append(keys, GpgKey{UserIDs: []string{}})
			cur = &keys[len(keys)-1]
			cur.KeyID, cur.Bits = parts[4], parts[2]
			if ts, err := strconv.ParseInt(parts[5], 10, 64); err == nil {
				cur.CreatedAt = time.Unix(ts, 0).UTC().Format("2006-01-02")
			}
		case "fpr":
			if cur != nil {
				cur.Fingerprint = parts[9]
			}
		case "uid":
			if cur != nil && parts[9] != "" {
				cur.UserIDs = append(cur.UserIDs, parts[9])
			}
		}
	}
	return keys
}

// ── handlers ────────────────────────────────────────────────────

// POST /api/auth/gpg/generate — создать ключ подписи прямо в keyring'е aptly.
func (a *auth) handleGpgGenerate(w http.ResponseWriter, r *http.Request) {
	var req struct {
		Name       string `json:"name"`
		Email      string `json:"email"`
		Comment    string `json:"comment"`
		Passphrase string `json:"passphrase"`
		Bits       int    `json:"bits"`
	}
	if err := json.NewDecoder(http.MaxBytesReader(w, r.Body, 4<<10)).Decode(&req); err != nil ||
		strings.TrimSpace(req.Name) == "" || !strings.Contains(req.Email, "@") {
		httpError(w, http.StatusBadRequest, "name and valid email required")
		return
	}
	if req.Bits != 2048 && req.Bits != 4096 {
		req.Bits = 4096
	}

	var b strings.Builder
	fmt.Fprintf(&b, "Key-Type: RSA\nKey-Length: %d\nKey-Usage: sign\n", req.Bits)
	fmt.Fprintf(&b, "Name-Real: %s\nName-Email: %s\n", strings.TrimSpace(req.Name), strings.TrimSpace(req.Email))
	if c := strings.TrimSpace(req.Comment); c != "" {
		fmt.Fprintf(&b, "Name-Comment: %s\n", c)
	}
	b.WriteString("Expire-Date: 0\n")
	if req.Passphrase == "" {
		b.WriteString("%no-protection\n")
	}
	b.WriteString("%commit\n")

	dir, err := os.MkdirTemp("", "aptly-gw-gpg")
	if err != nil {
		httpError(w, http.StatusInternalServerError, "temp dir failed")
		return
	}
	defer func() { _ = os.RemoveAll(dir) }()

	param := filepath.Join(dir, "params")
	if err := os.WriteFile(param, []byte(b.String()), 0o600); err != nil {
		httpError(w, http.StatusInternalServerError, "temp file failed")
		return
	}

	args := []string{"--gen-key", param}
	if req.Passphrase != "" {
		args = append([]string{"--pinentry-mode", "loopback", "--passphrase", req.Passphrase}, args...)
	}
	if _, err := runGPG(args...); err != nil {
		httpError(w, http.StatusBadRequest, err.Error())
		return
	}

	w.Header().Set("Content-Type", "application/json")
	_ = json.NewEncoder(w).Encode(map[string]bool{"ok": true})
}

// GET /api/auth/gpg/keys — список секретных ключей подписи.
func (a *auth) handleGpgList(w http.ResponseWriter, r *http.Request) {
	out, err := runGPG("--with-colons", "--list-secret-keys")
	if err != nil {
		// пустой keyring → gpg ошибок не даёт; любые другие ошибки отдаём
		httpError(w, http.StatusInternalServerError, err.Error())
		return
	}
	w.Header().Set("Content-Type", "application/json")
	_ = json.NewEncoder(w).Encode(map[string][]GpgKey{"keys": parseSecretKeys(out)})
}

// GET /api/auth/gpg/keys/{id}/export — ASCII-armored публичный ключ.
func (a *auth) handleGpgExport(w http.ResponseWriter, r *http.Request) {
	id := r.PathValue("id")
	out, err := runGPG("--armor", "--export", id)
	if err != nil || !strings.Contains(out, "BEGIN PGP") {
		httpError(w, http.StatusNotFound, "key not found")
		return
	}
	w.Header().Set("Content-Type", "application/json")
	_ = json.NewEncoder(w).Encode(map[string]string{"armor": out})
}

// DELETE /api/auth/gpg/keys/{id} — удалить пару ключей (secret+public).
func (a *auth) handleGpgDelete(w http.ResponseWriter, r *http.Request) {
	id := r.PathValue("id")
	if _, err := runGPG("--delete-secret-and-public-key", id); err != nil {
		httpError(w, http.StatusBadRequest, err.Error())
		return
	}
	w.Header().Set("Content-Type", "application/json")
	_ = json.NewEncoder(w).Encode(map[string]bool{"ok": true})
}
