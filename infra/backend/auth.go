package main

import (
	"context"
	"crypto/rand"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"errors"
	"net/http"
	"strconv"
	"strings"
	"time"

	"golang.org/x/crypto/bcrypt"
)

const sessionCookie = "aptly_session"

// dummyHash выравнивает время ответа при несуществующем логине.
const dummyHash = "$2a$10$N9qo8uLOickgx2ZMRZoMyeIjZAgcfl7p92ldGxad68LJZdL17lhWy"

const roleAdmin = "admin"
const roleViewer = "viewer"

type auth struct {
	st  *store
	cfg config
}

func newAuth(st *store, cfg config) *auth {
	return &auth{st: st, cfg: cfg}
}

type ctxKey int

const userKey ctxKey = iota

func userFrom(r *http.Request) principal {
	if v, ok := r.Context().Value(userKey).(principal); ok {
		return v
	}
	return principal{}
}

func httpError(w http.ResponseWriter, status int, msg string) {
	w.Header().Set("Content-Type", "application/json")
	w.WriteHeader(status)
	_ = json.NewEncoder(w).Encode(map[string]string{"error": msg})
}

// require пропускает сессию (cookie) или PAT (Authorization: Bearer npat_…).
func (a *auth) require(next http.Handler) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if c, err := r.Cookie(sessionCookie); err == nil {
			p, ok, err := a.st.sessionLogin(c.Value)
			if err != nil {
				httpError(w, http.StatusInternalServerError, "internal error")
				return
			}
			if ok {
				ctx := context.WithValue(r.Context(), userKey, p)
				next.ServeHTTP(w, r.WithContext(ctx))
				return
			}
		}
		if h := r.Header.Get("Authorization"); strings.HasPrefix(h, "Bearer ") {
			secret := strings.TrimSpace(strings.TrimPrefix(h, "Bearer "))
			sum := sha256.Sum256([]byte(secret))
			p, ok, err := a.st.tokenPrincipal(hex.EncodeToString(sum[:]))
			if err != nil {
				httpError(w, http.StatusInternalServerError, "internal error")
				return
			}
			if ok {
				ctx := context.WithValue(r.Context(), userKey, p)
				next.ServeHTTP(w, r.WithContext(ctx))
				return
			}
		}
		httpError(w, http.StatusUnauthorized, "unauthorized")
	})
}

// requireAdmin — только роль admin.
func (a *auth) requireAdmin(next http.Handler) http.Handler {
	return a.require(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if userFrom(r).Role != roleAdmin {
			httpError(w, http.StatusForbidden, "admin role required")
			return
		}
		next.ServeHTTP(w, r)
	}))
}

// requireViewerOrAdmin пропускает любой роли, но viewer'у разрешает только GET.
func (a *auth) requireViewerOrAdmin(next http.Handler) http.Handler {
	return a.require(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if userFrom(r).Role == roleViewer && r.Method != http.MethodGet {
			httpError(w, http.StatusForbidden, "viewer role is read-only")
			return
		}
		next.ServeHTTP(w, r)
	}))
}

func (a *auth) handleLogin(w http.ResponseWriter, r *http.Request) {
	var req struct {
		Login    string `json:"login"`
		Password string `json:"password"`
	}
	if err := json.NewDecoder(http.MaxBytesReader(w, r.Body, 4<<10)).Decode(&req); err != nil ||
		req.Login == "" || req.Password == "" {
		httpError(w, http.StatusBadRequest, "login and password required")
		return
	}

	id, hash, role, err := a.st.userByLogin(req.Login)
	if err != nil {
		_ = bcrypt.CompareHashAndPassword([]byte(dummyHash), []byte(req.Password))
		httpError(w, http.StatusUnauthorized, "invalid credentials")
		return
	}
	if bcrypt.CompareHashAndPassword([]byte(hash), []byte(req.Password)) != nil {
		httpError(w, http.StatusUnauthorized, "invalid credentials")
		return
	}

	token, expires, err := a.st.createSession(id, a.cfg.SessionTTL)
	if err != nil {
		httpError(w, http.StatusInternalServerError, "session create failed")
		return
	}
	http.SetCookie(w, &http.Cookie{
		Name:     sessionCookie,
		Value:    token,
		Path:     "/",
		HttpOnly: true,
		SameSite: http.SameSiteLaxMode,
		Expires:  expires,
	})
	w.Header().Set("Content-Type", "application/json")
	_ = json.NewEncoder(w).Encode(map[string]string{"login": req.Login, "role": role})
}

func (a *auth) handleLogout(w http.ResponseWriter, r *http.Request) {
	if c, err := r.Cookie(sessionCookie); err == nil {
		a.st.deleteSession(c.Value)
	}
	http.SetCookie(w, &http.Cookie{
		Name:     sessionCookie,
		Value:    "",
		Path:     "/",
		HttpOnly: true,
		SameSite: http.SameSiteLaxMode,
		Expires:  time.Unix(0, 0),
	})
	w.Header().Set("Content-Type", "application/json")
	_ = json.NewEncoder(w).Encode(map[string]bool{"ok": true})
}

func (a *auth) handleMe(w http.ResponseWriter, r *http.Request) {
	p := userFrom(r)
	w.Header().Set("Content-Type", "application/json")
	_ = json.NewEncoder(w).Encode(map[string]string{"login": p.Login, "role": p.Role})
}

func (a *auth) handleAudit(w http.ResponseWriter, r *http.Request) {
	limit := 200
	if v := r.URL.Query().Get("limit"); v != "" {
		if n, err := strconv.Atoi(v); err == nil && n > 0 && n <= 1000 {
			limit = n
		}
	}
	entries, err := a.st.listAudit(limit)
	if err != nil {
		httpError(w, http.StatusInternalServerError, "audit read failed")
		return
	}
	w.Header().Set("Content-Type", "application/json")
	_ = json.NewEncoder(w).Encode(entries)
}

func (a *auth) handleProfileGet(w http.ResponseWriter, r *http.Request) {
	login := userFrom(r).Login
	email, err := a.st.userEmail(login)
	if err != nil {
		httpError(w, http.StatusInternalServerError, "internal error")
		return
	}
	w.Header().Set("Content-Type", "application/json")
	_ = json.NewEncoder(w).Encode(map[string]string{"login": login, "email": email})
}

func (a *auth) handleProfileUpdate(w http.ResponseWriter, r *http.Request) {
	var req struct {
		Email string `json:"email"`
	}
	if err := json.NewDecoder(http.MaxBytesReader(w, r.Body, 4<<10)).Decode(&req); err != nil ||
		len(req.Email) > 254 {
		httpError(w, http.StatusBadRequest, "bad request")
		return
	}
	if err := a.st.updateEmail(userFrom(r).Login, strings.TrimSpace(req.Email)); err != nil {
		httpError(w, http.StatusInternalServerError, "update failed")
		return
	}
	w.Header().Set("Content-Type", "application/json")
	_ = json.NewEncoder(w).Encode(map[string]bool{"ok": true})
}

func (a *auth) handlePasswordChange(w http.ResponseWriter, r *http.Request) {
	var req struct {
		OldPassword string `json:"old_password"`
		NewPassword string `json:"new_password"`
	}
	if err := json.NewDecoder(http.MaxBytesReader(w, r.Body, 4<<10)).Decode(&req); err != nil {
		httpError(w, http.StatusBadRequest, "bad request")
		return
	}
	if req.OldPassword == "" || len(req.NewPassword) < 8 {
		httpError(w, http.StatusBadRequest, "new password must be at least 8 characters")
		return
	}
	keepToken := ""
	if c, err := r.Cookie(sessionCookie); err == nil {
		keepToken = c.Value
	}
	if err := a.st.changePassword(userFrom(r).Login, req.OldPassword, req.NewPassword, keepToken); err != nil {
		if errors.Is(err, errBadCredentials) {
			httpError(w, http.StatusUnauthorized, "invalid credentials")
			return
		}
		httpError(w, http.StatusInternalServerError, "internal error")
		return
	}
	w.Header().Set("Content-Type", "application/json")
	_ = json.NewEncoder(w).Encode(map[string]bool{"ok": true})
}

// ── Users (admin) ───────────────────────────────────────────────

func (a *auth) handleUsersList(w http.ResponseWriter, r *http.Request) {
	users, err := a.st.listUsers()
	if err != nil {
		httpError(w, http.StatusInternalServerError, "internal error")
		return
	}
	w.Header().Set("Content-Type", "application/json")
	_ = json.NewEncoder(w).Encode(users)
}

func (a *auth) handleUserCreate(w http.ResponseWriter, r *http.Request) {
	var req struct {
		Login    string `json:"login"`
		Password string `json:"password"`
		Email    string `json:"email"`
		Role     string `json:"role"`
	}
	if err := json.NewDecoder(http.MaxBytesReader(w, r.Body, 4<<10)).Decode(&req); err != nil {
		httpError(w, http.StatusBadRequest, "bad request")
		return
	}
	if len(req.Login) < 2 || len(req.Password) < 8 {
		httpError(w, http.StatusBadRequest, "login >= 2 chars, password >= 8 chars")
		return
	}
	if req.Role != roleAdmin && req.Role != roleViewer {
		req.Role = roleViewer
	}
	if err := a.st.createUser(req.Login, req.Password, strings.TrimSpace(req.Email), req.Role); err != nil {
		httpError(w, http.StatusConflict, "user exists")
		return
	}
	w.Header().Set("Content-Type", "application/json")
	w.WriteHeader(http.StatusCreated)
	_ = json.NewEncoder(w).Encode(map[string]bool{"ok": true})
}

func (a *auth) handleUserUpdate(w http.ResponseWriter, r *http.Request) {
	login := r.PathValue("login")
	var req struct {
		Email *string `json:"email"`
		Role  *string `json:"role"`
	}
	if err := json.NewDecoder(http.MaxBytesReader(w, r.Body, 4<<10)).Decode(&req); err != nil {
		httpError(w, http.StatusBadRequest, "bad request")
		return
	}
	if req.Role != nil && *req.Role != roleAdmin && *req.Role != roleViewer {
		httpError(w, http.StatusBadRequest, "bad role")
		return
	}
	if req.Role != nil && login == userFrom(r).Login {
		httpError(w, http.StatusBadRequest, "cannot change own role")
		return
	}
	if err := a.st.updateUser(login, req.Email, req.Role); err != nil {
		httpError(w, http.StatusInternalServerError, "update failed")
		return
	}
	w.Header().Set("Content-Type", "application/json")
	_ = json.NewEncoder(w).Encode(map[string]bool{"ok": true})
}

func (a *auth) handleUserDelete(w http.ResponseWriter, r *http.Request) {
	login := r.PathValue("login")
	if login == userFrom(r).Login {
		httpError(w, http.StatusBadRequest, "cannot delete yourself")
		return
	}
	if err := a.st.deleteUser(login); err != nil {
		httpError(w, http.StatusInternalServerError, "delete failed")
		return
	}
	w.Header().Set("Content-Type", "application/json")
	_ = json.NewEncoder(w).Encode(map[string]bool{"ok": true})
}

func (a *auth) handleUserPasswordReset(w http.ResponseWriter, r *http.Request) {
	login := r.PathValue("login")
	var req struct {
		Password string `json:"password"`
	}
	if err := json.NewDecoder(http.MaxBytesReader(w, r.Body, 4<<10)).Decode(&req); err != nil ||
		len(req.Password) < 8 {
		httpError(w, http.StatusBadRequest, "password >= 8 chars")
		return
	}
	if err := a.st.resetPassword(login, req.Password); err != nil {
		httpError(w, http.StatusInternalServerError, "reset failed")
		return
	}
	w.Header().Set("Content-Type", "application/json")
	_ = json.NewEncoder(w).Encode(map[string]bool{"ok": true})
}

// ── PAT (собственные токены пользователя) ───────────────────────

func (a *auth) handleTokensList(w http.ResponseWriter, r *http.Request) {
	p := userFrom(r)
	id, _, _, err := a.st.userByLogin(p.Login)
	if err != nil {
		httpError(w, http.StatusInternalServerError, "internal error")
		return
	}
	tokens, err := a.st.listTokens(int64(id))
	if err != nil {
		httpError(w, http.StatusInternalServerError, "internal error")
		return
	}
	w.Header().Set("Content-Type", "application/json")
	_ = json.NewEncoder(w).Encode(tokens)
}

func (a *auth) handleTokenCreate(w http.ResponseWriter, r *http.Request) {
	var req struct {
		Name    string `json:"name"`
		TtlDays int    `json:"ttl_days"`
	}
	if err := json.NewDecoder(http.MaxBytesReader(w, r.Body, 4<<10)).Decode(&req); err != nil ||
		len(req.Name) < 1 || len(req.Name) > 64 {
		httpError(w, http.StatusBadRequest, "name required (1-64 chars)")
		return
	}

	secretBytes := make([]byte, 24)
	if _, err := rand.Read(secretBytes); err != nil {
		httpError(w, http.StatusInternalServerError, "internal error")
		return
	}
	secret := "npat_" + hex.EncodeToString(secretBytes)
	sum := sha256.Sum256([]byte(secret))
	prefix := secret[:12]

	p := userFrom(r)
	id, _, _, err := a.st.userByLogin(p.Login)
	if err != nil {
		httpError(w, http.StatusInternalServerError, "internal error")
		return
	}

	var ttl *time.Duration
	if req.TtlDays > 0 {
		d := time.Duration(req.TtlDays) * 24 * time.Hour
		ttl = &d
	}
	if _, err := a.st.createToken(int64(id), req.Name, hex.EncodeToString(sum[:]), prefix, ttl); err != nil {
		httpError(w, http.StatusInternalServerError, "create failed")
		return
	}

	// Секрет показываем ровно один раз.
	w.Header().Set("Content-Type", "application/json")
	w.WriteHeader(http.StatusCreated)
	_ = json.NewEncoder(w).Encode(map[string]string{"token": secret})
}

func (a *auth) handleTokenDelete(w http.ResponseWriter, r *http.Request) {
	id, err := strconv.ParseInt(r.PathValue("id"), 10, 64)
	if err != nil {
		httpError(w, http.StatusBadRequest, "bad id")
		return
	}
	p := userFrom(r)
	uid, _, _, err := a.st.userByLogin(p.Login)
	if err != nil {
		httpError(w, http.StatusInternalServerError, "internal error")
		return
	}
	if err := a.st.deleteToken(int64(uid), id); err != nil {
		httpError(w, http.StatusInternalServerError, "delete failed")
		return
	}
	w.Header().Set("Content-Type", "application/json")
	_ = json.NewEncoder(w).Encode(map[string]bool{"ok": true})
}
