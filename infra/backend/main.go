package main

import (
	"errors"
	"log/slog"
	"net/http"
	"os"
	"strconv"
	"strings"
	"time"
)

type config struct {
	Listen     string
	AptlyURL   string
	DBPath     string
	SessionTTL time.Duration
	AdminUser  string
	AdminPass  string
	BodyLimit  int64
}

func loadConfig() config {
	return config{
		Listen:     envOr("LISTEN", ":8081"),
		AptlyURL:   strings.TrimRight(envOr("APTLY_URL", "http://aptly:8080"), "/"),
		DBPath:     envOr("DB_PATH", "/data/backend.db"),
		SessionTTL: envDuration("SESSION_TTL", 72*time.Hour),
		AdminUser:  envOr("ADMIN_USER", "admin"),
		AdminPass:  envOr("ADMIN_PASS", "admin"),
		BodyLimit:  envInt64("BODY_LIMIT", 4<<30),
	}
}

func envOr(key, def string) string {
	if v := os.Getenv(key); v != "" {
		return v
	}
	return def
}

func envDuration(key string, def time.Duration) time.Duration {
	if v := os.Getenv(key); v != "" {
		if d, err := time.ParseDuration(v); err == nil {
			return d
		}
		slog.Warn("invalid duration env, using default", "key", key, "default", def.String())
	}
	return def
}

func envInt64(key string, def int64) int64 {
	if v := os.Getenv(key); v != "" {
		if n, err := strconv.ParseInt(v, 10, 64); err == nil {
			return n
		}
		slog.Warn("invalid int env, using default", "key", key, "default", def)
	}
	return def
}

func main() {
	slog.SetDefault(slog.New(slog.NewJSONHandler(os.Stdout, nil)))

	cfg := loadConfig()

	st, err := openStore(cfg.DBPath)
	if err != nil {
		slog.Error("open store", "err", err)
		os.Exit(1)
	}
	defer st.Close()

	if err := st.bootstrapAdmin(cfg.AdminUser, cfg.AdminPass); err != nil {
		slog.Error("bootstrap admin", "err", err)
		os.Exit(1)
	}

	a := newAuth(st, cfg)

	mux := http.NewServeMux()
	mux.HandleFunc("POST /api/auth/login", a.handleLogin)
	mux.Handle("POST /api/auth/logout", a.require(http.HandlerFunc(a.handleLogout)))
	mux.Handle("GET /api/auth/me", a.require(http.HandlerFunc(a.handleMe)))
	mux.Handle("GET /api/auth/audit", a.requireAdmin(http.HandlerFunc(a.handleAudit)))
	mux.Handle("GET /api/auth/profile", a.require(http.HandlerFunc(a.handleProfileGet)))
	mux.Handle("PUT /api/auth/profile", a.require(http.HandlerFunc(a.handleProfileUpdate)))
	mux.Handle("POST /api/auth/password", a.require(http.HandlerFunc(a.handlePasswordChange)))

	// Users — только admin
	mux.Handle("GET /api/auth/users", a.requireAdmin(http.HandlerFunc(a.handleUsersList)))
	mux.Handle("POST /api/auth/users", a.requireAdmin(http.HandlerFunc(a.handleUserCreate)))
	mux.Handle("PUT /api/auth/users/{login}", a.requireAdmin(http.HandlerFunc(a.handleUserUpdate)))
	mux.Handle("DELETE /api/auth/users/{login}", a.requireAdmin(http.HandlerFunc(a.handleUserDelete)))
	mux.Handle("POST /api/auth/users/{login}/password", a.requireAdmin(http.HandlerFunc(a.handleUserPasswordReset)))

	// PAT — свои токены у любого аутентифицированного
	mux.Handle("GET /api/auth/tokens", a.require(http.HandlerFunc(a.handleTokensList)))
	mux.Handle("POST /api/auth/tokens", a.require(http.HandlerFunc(a.handleTokenCreate)))
	mux.Handle("DELETE /api/auth/tokens/{id}", a.require(http.HandlerFunc(a.handleTokenDelete)))

	// GPG-ключи подписи: живёт в keyring'е aptly (общий том), генерируем тут
	mux.Handle("POST /api/auth/gpg/generate", a.requireAdmin(http.HandlerFunc(a.handleGpgGenerate)))
	mux.Handle("GET /api/auth/gpg/keys", a.requireAdmin(http.HandlerFunc(a.handleGpgList)))
	mux.Handle("GET /api/auth/gpg/keys/{id}/export", a.requireAdmin(http.HandlerFunc(a.handleGpgExport)))
	mux.Handle("DELETE /api/auth/gpg/keys/{id}", a.requireAdmin(http.HandlerFunc(a.handleGpgDelete)))

	// Всё прочее /api/* — в aptly; viewer читает, но не меняет
	mux.Handle("/api/", a.requireViewerOrAdmin(withAudit(st, newProxy(cfg))))

	srv := &http.Server{
		Addr:              cfg.Listen,
		Handler:           mux,
		ReadHeaderTimeout: 10 * time.Second,
		IdleTimeout:       120 * time.Second,
	}

	slog.Info("aptly-gw listening", "addr", cfg.Listen, "aptly", cfg.AptlyURL)
	if err := srv.ListenAndServe(); err != nil && !errors.Is(err, http.ErrServerClosed) {
		slog.Error("serve", "err", err)
		os.Exit(1)
	}
}
