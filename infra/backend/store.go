package main

import (
	"crypto/rand"
	"database/sql"
	"encoding/hex"
	"errors"
	"log/slog"
	"strings"
	"time"

	"golang.org/x/crypto/bcrypt"

	_ "modernc.org/sqlite"
)

// errBadCredentials — старый пароль/PAT не подошли.
var errBadCredentials = errors.New("invalid credentials")

type store struct {
	db *sql.DB
}

func openStore(path string) (*store, error) {
	db, err := sql.Open("sqlite", path+"?_pragma=busy_timeout(5000)&_pragma=journal_mode(WAL)&_pragma=foreign_keys(1)")
	if err != nil {
		return nil, err
	}
	// SQLite не любит конкурентных писателей: один коннект на процесс.
	db.SetMaxOpenConns(1)
	s := &store{db: db}
	if err := s.migrate(); err != nil {
		db.Close()
		return nil, err
	}
	return s, nil
}

func (s *store) Close() error { return s.db.Close() }

func (s *store) migrate() error {
	_, err := s.db.Exec(`
CREATE TABLE IF NOT EXISTS users (
	id         INTEGER PRIMARY KEY AUTOINCREMENT,
	login      TEXT NOT NULL UNIQUE,
	pass_hash  TEXT NOT NULL,
	created_at TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP
);
CREATE TABLE IF NOT EXISTS sessions (
	token      TEXT PRIMARY KEY,
	user_id    INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
	expires_at TIMESTAMP NOT NULL,
	created_at TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP
);
CREATE INDEX IF NOT EXISTS idx_sessions_expires ON sessions(expires_at);
CREATE TABLE IF NOT EXISTS audit (
	id         INTEGER PRIMARY KEY AUTOINCREMENT,
	login      TEXT NOT NULL,
	method     TEXT NOT NULL,
	path       TEXT NOT NULL,
	status     INTEGER NOT NULL,
	created_at TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP
);
CREATE TABLE IF NOT EXISTS tokens (
	id          INTEGER PRIMARY KEY AUTOINCREMENT,
	user_id     INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
	name        TEXT NOT NULL,
	token_hash  TEXT NOT NULL UNIQUE,
	prefix      TEXT NOT NULL,
	expires_at  TIMESTAMP,
	created_at  TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP,
	last_used_at TIMESTAMP
);
CREATE INDEX IF NOT EXISTS idx_tokens_user ON tokens(user_id);
`)
	if err != nil {
		return err
	}
	// Лёгкие миграции: повторные запуски игнорируем ("duplicate column").
	for _, q := range []string{
		`ALTER TABLE users ADD COLUMN email TEXT NOT NULL DEFAULT ''`,
		`ALTER TABLE users ADD COLUMN role TEXT NOT NULL DEFAULT 'admin'`,
	} {
		if _, err := s.db.Exec(q); err != nil {
			if !strings.Contains(err.Error(), "duplicate column") {
				return err
			}
		}
	}
	return nil
}

// bootstrapAdmin создаёт первого пользователя, если таблица пуста, и
// гарантирует bootstrap-логину роль admin (самовосстановление после миграций).
func (s *store) bootstrapAdmin(login, pass string) error {
	if _, err := s.db.Exec(`UPDATE users SET role = 'admin' WHERE login = ? AND role <> 'admin'`, login); err != nil {
		return err
	}
	var n int
	if err := s.db.QueryRow(`SELECT COUNT(*) FROM users`).Scan(&n); err != nil {
		return err
	}
	if n > 0 {
		return nil
	}
	h, err := bcrypt.GenerateFromPassword([]byte(pass), bcrypt.DefaultCost)
	if err != nil {
		return err
	}
	if _, err := s.db.Exec(`INSERT INTO users(login, pass_hash, role) VALUES(?, ?, 'admin')`, login, string(h)); err != nil {
		return err
	}
	slog.Info("admin user created", "login", login)
	return nil
}

// ── Users ───────────────────────────────────────────────────────

type UserRecord struct {
	ID        int64  `json:"id"`
	Login     string `json:"login"`
	Email     string `json:"email"`
	Role      string `json:"role"`
	CreatedAt string `json:"created_at"`
}

func (s *store) userByLogin(login string) (id int, hash string, role string, err error) {
	err = s.db.QueryRow(`SELECT id, pass_hash, role FROM users WHERE login = ?`, login).Scan(&id, &hash, &role)
	return
}

func (s *store) listUsers() ([]UserRecord, error) {
	rows, err := s.db.Query(`SELECT id, login, email, role, created_at FROM users ORDER BY login`)
	if err != nil {
		return nil, err
	}
	defer rows.Close()

	out := make([]UserRecord, 0)
	for rows.Next() {
		var u UserRecord
		if err := rows.Scan(&u.ID, &u.Login, &u.Email, &u.Role, &u.CreatedAt); err != nil {
			return nil, err
		}
		out = append(out, u)
	}
	return out, rows.Err()
}

func (s *store) createUser(login, pass, email, role string) error {
	h, err := bcrypt.GenerateFromPassword([]byte(pass), bcrypt.DefaultCost)
	if err != nil {
		return err
	}
	_, err = s.db.Exec(`INSERT INTO users(login, pass_hash, email, role) VALUES(?, ?, ?, ?)`,
		login, string(h), email, role)
	return err
}

func (s *store) updateUser(login string, email *string, role *string) error {
	if email != nil {
		if _, err := s.db.Exec(`UPDATE users SET email = ? WHERE login = ?`, *email, login); err != nil {
			return err
		}
	}
	if role != nil {
		if _, err := s.db.Exec(`UPDATE users SET role = ? WHERE login = ?`, *role, login); err != nil {
			return err
		}
	}
	return nil
}

func (s *store) deleteUser(login string) error {
	_, err := s.db.Exec(`DELETE FROM users WHERE login = ?`, login)
	return err
}

// resetPassword ставит новый пароль и убивает все сессии пользователя.
func (s *store) resetPassword(login, newPass string) error {
	id, _, _, err := s.userByLogin(login)
	if err != nil {
		return err
	}
	h, err := bcrypt.GenerateFromPassword([]byte(newPass), bcrypt.DefaultCost)
	if err != nil {
		return err
	}
	if _, err := s.db.Exec(`UPDATE users SET pass_hash = ? WHERE id = ?`, string(h), id); err != nil {
		return err
	}
	_, err = s.db.Exec(`DELETE FROM sessions WHERE user_id = ?`, id)
	return err
}

func (s *store) userEmail(login string) (string, error) {
	var email string
	err := s.db.QueryRow(`SELECT email FROM users WHERE login = ?`, login).Scan(&email)
	return email, err
}

func (s *store) updateEmail(login, email string) error {
	_, err := s.db.Exec(`UPDATE users SET email = ? WHERE login = ?`, email, login)
	return err
}

// changePassword проверяет старый пароль, ставит новый и убивает все
// прочие сессии пользователя, кроме текущей (keepToken).
func (s *store) changePassword(login, oldPass, newPass, keepToken string) error {
	id, hash, _, err := s.userByLogin(login)
	if err != nil {
		return err
	}
	if bcrypt.CompareHashAndPassword([]byte(hash), []byte(oldPass)) != nil {
		return errBadCredentials
	}
	newHash, err := bcrypt.GenerateFromPassword([]byte(newPass), bcrypt.DefaultCost)
	if err != nil {
		return err
	}
	if _, err := s.db.Exec(`UPDATE users SET pass_hash = ? WHERE id = ?`, string(newHash), id); err != nil {
		return err
	}
	_, err = s.db.Exec(`DELETE FROM sessions WHERE user_id = ? AND token <> ?`, id, keepToken)
	return err
}

// ── Sessions ────────────────────────────────────────────────────

func (s *store) createSession(userID int, ttl time.Duration) (token string, expires time.Time, err error) {
	b := make([]byte, 32)
	if _, err = rand.Read(b); err != nil {
		return "", time.Time{}, err
	}
	token = hex.EncodeToString(b)
	expires = time.Now().Add(ttl)
	_, err = s.db.Exec(`INSERT INTO sessions(token, user_id, expires_at) VALUES(?, ?, ?)`,
		token, userID, expires.UTC())
	return token, expires, err
}

type principal struct {
	Login string
	Role  string
}

func (s *store) sessionLogin(token string) (principal, bool, error) {
	var p principal
	row := s.db.QueryRow(`
SELECT u.login, u.role
  FROM sessions s
  JOIN users u ON u.id = s.user_id
 WHERE s.token = ? AND s.expires_at > ?`, token, time.Now().UTC())
	err := row.Scan(&p.Login, &p.Role)
	if errors.Is(err, sql.ErrNoRows) {
		return principal{}, false, nil
	}
	if err != nil {
		return principal{}, false, err
	}
	return p, true, nil
}

func (s *store) deleteSession(token string) {
	if _, err := s.db.Exec(`DELETE FROM sessions WHERE token = ?`, token); err != nil {
		slog.Warn("delete session", "err", err)
	}
}

// ── PAT ─────────────────────────────────────────────────────────

type TokenRecord struct {
	ID        int64   `json:"id"`
	Name      string  `json:"name"`
	Prefix    string  `json:"prefix"`
	ExpiresAt *string `json:"expires_at"`
	CreatedAt string  `json:"created_at"`
}

func (s *store) createToken(userID int64, name, tokenHash, prefix string, ttl *time.Duration) (int64, error) {
	var expires interface{}
	if ttl != nil {
		expires = time.Now().Add(*ttl).UTC()
	}
	res, err := s.db.Exec(`
INSERT INTO tokens(user_id, name, token_hash, prefix, expires_at)
VALUES(?, ?, ?, ?, ?)`, userID, name, tokenHash, prefix, expires)
	if err != nil {
		return 0, err
	}
	return res.LastInsertId()
}

func (s *store) listTokens(userID int64) ([]TokenRecord, error) {
	rows, err := s.db.Query(`
SELECT id, name, prefix,
       CASE WHEN expires_at IS NULL THEN NULL ELSE strftime('%Y-%m-%dT%H:%M:%SZ', expires_at) END,
       strftime('%Y-%m-%dT%H:%M:%SZ', created_at)
  FROM tokens WHERE user_id = ? ORDER BY id DESC`, userID)
	if err != nil {
		return nil, err
	}
	defer rows.Close()

	out := make([]TokenRecord, 0)
	for rows.Next() {
		var t TokenRecord
		var exp sql.NullString
		if err := rows.Scan(&t.ID, &t.Name, &t.Prefix, &exp, &t.CreatedAt); err != nil {
			return nil, err
		}
		if exp.Valid {
			t.ExpiresAt = &exp.String
		}
		out = append(out, t)
	}
	return out, rows.Err()
}

func (s *store) deleteToken(userID, id int64) error {
	_, err := s.db.Exec(`DELETE FROM tokens WHERE id = ? AND user_id = ?`, id, userID)
	return err
}

// tokenPrincipal аутентифицирует по sha256(PAT-секрета).
func (s *store) tokenPrincipal(tokenHash string) (principal, bool, error) {
	var p principal
	var userID int64
	row := s.db.QueryRow(`
SELECT u.login, u.role, t.user_id
  FROM tokens t
  JOIN users u ON u.id = t.user_id
 WHERE t.token_hash = ?
   AND (t.expires_at IS NULL OR t.expires_at > ?)`, tokenHash, time.Now().UTC())
	err := row.Scan(&p.Login, &p.Role, &userID)
	if errors.Is(err, sql.ErrNoRows) {
		return principal{}, false, nil
	}
	if err != nil {
		return principal{}, false, err
	}
	if _, err := s.db.Exec(`UPDATE tokens SET last_used_at = ? WHERE user_id = ? AND token_hash = ?`,
		time.Now().UTC(), userID, tokenHash); err != nil {
		slog.Warn("token last_used update", "err", err)
	}
	return p, true, nil
}

// ── Audit ───────────────────────────────────────────────────────

// AuditEntry — строка журнала действий над aptly.
type AuditEntry struct {
	ID        int64  `json:"id"`
	Login     string `json:"login"`
	Method    string `json:"method"`
	Path      string `json:"path"`
	Status    int    `json:"status"`
	CreatedAt string `json:"created_at"`
}

func (s *store) writeAudit(login, method, path string, status int) {
	if _, err := s.db.Exec(`INSERT INTO audit(login, method, path, status) VALUES(?, ?, ?, ?)`,
		login, method, path, status); err != nil {
		slog.Warn("audit write", "err", err)
	}
}

func (s *store) listAudit(limit int) ([]AuditEntry, error) {
	rows, err := s.db.Query(
		`SELECT id, login, method, path, status, created_at
		   FROM audit ORDER BY id DESC LIMIT ?`, limit)
	if err != nil {
		return nil, err
	}
	defer rows.Close()

	out := make([]AuditEntry, 0, limit)
	for rows.Next() {
		var e AuditEntry
		if err := rows.Scan(&e.ID, &e.Login, &e.Method, &e.Path, &e.Status, &e.CreatedAt); err != nil {
			return nil, err
		}
		out = append(out, e)
	}
	return out, rows.Err()
}
