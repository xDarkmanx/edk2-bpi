package main

import (
	"log/slog"
	"net/http"
	"net/http/httputil"
	"net/url"
)

func newProxy(cfg config) http.Handler {
	u, err := url.Parse(cfg.AptlyURL)
	if err != nil {
		slog.Error("bad APTLY_URL", "url", cfg.AptlyURL, "err", err)
		panic(err)
	}
	rp := httputil.NewSingleHostReverseProxy(u)
	orig := rp.Director
	rp.Director = func(r *http.Request) {
		orig(r)
		r.Host = u.Host
	}
	rp.ErrorHandler = func(w http.ResponseWriter, r *http.Request, err error) {
		slog.Error("aptly proxy", "method", r.Method, "path", r.URL.Path, "err", err)
		httpError(w, http.StatusBadGateway, "aptly unreachable")
	}

	// У aptly нет ограничения размера тела — ставим своё.
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if r.Body != nil {
			r.Body = http.MaxBytesReader(w, r.Body, cfg.BodyLimit)
		}
		rp.ServeHTTP(w, r)
	})
}

type statusWriter struct {
	http.ResponseWriter
	status int
}

func (sw *statusWriter) WriteHeader(code int) {
	sw.status = code
	sw.ResponseWriter.WriteHeader(code)
}

// Flush сохраняет потоковую семантику (долгие /api/tasks-wait и т.п.).
func (sw *statusWriter) Flush() {
	if f, ok := sw.ResponseWriter.(http.Flusher); ok {
		f.Flush()
	}
}

func withAudit(st *store, next http.Handler) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		sw := &statusWriter{ResponseWriter: w, status: http.StatusOK}
		next.ServeHTTP(sw, r)
		if login := userFrom(r).Login; login != "" {
			go st.writeAudit(login, r.Method, r.URL.Path, sw.status)
		}
	})
}
