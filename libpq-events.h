#ifndef ZIRAN_LIBPQ_EVENTS_H
#define ZIRAN_LIBPQ_EVENTS_H
#ifndef ZIRAN_LIBPQ_FE_H
#include "libpq-fe.h"
#endif

/* Offline owner for registrations. No socket or server session is created. */
static inline PGconn *pq_event_context(void) {
  return calloc(1, sizeof(PGconn));
}

static inline pq_event *pq_find_event(pq_event *e, PGEventProc proc) {
  while (e && e->proc != proc) {
    e = e->next;
  }
  return e;
}

static inline int PQregisterEventProc(PGconn *conn, PGEventProc proc, const char *name,
                                      void *pass) {
  if (!conn || !proc || !name || !*name) {
    return 0;
  }
  pq_event **tail = &conn->events;
  while (*tail) {
    if ((*tail)->proc == proc) {
      return 0;
    }
    tail = &(*tail)->next;
  }
  size_t length = strlen(name);
  if (length >= (size_t)-1 - sizeof(pq_event)) {
    return 0;
  }
  pq_event *e = calloc(1, sizeof(pq_event) + length + 1);
  if (!e) {
    return 0;
  }
  e->proc = proc;
  e->pass = pass;
  strcpy(e->name, name);
  *tail = e;
  PGEventRegister info = {conn};
  if (!proc(PGEVT_REGISTER, &info, pass)) {
    *tail = e->next;
    free(e);
    return 0;
  }
#ifdef ZIRAN_LIBPQ_ENGINE
  if (conn->watch) {
    conn->watch(conn);
  }
#endif
  return 1;
}

static inline void *PQinstanceData(const PGconn *conn, PGEventProc proc) {
  pq_event *e = conn ? pq_find_event(conn->events, proc) : NULL;
  return e ? e->data : NULL;
}

static inline int PQsetInstanceData(PGconn *conn, PGEventProc proc, void *data) {
  pq_event *e = conn ? pq_find_event(conn->events, proc) : NULL;
  if (!e) {
    return 0;
  }
  e->data = data;
  return 1;
}

static inline void *PQresultInstanceData(const PGresult *r, PGEventProc proc) {
  pq_event *e = r ? pq_find_event(r->events, proc) : NULL;
  return e ? e->data : NULL;
}

static inline int PQresultSetInstanceData(PGresult *r, PGEventProc proc, void *data) {
  pq_event *e = r ? pq_find_event(r->events, proc) : NULL;
  if (!e) {
    return 0;
  }
  e->data = data;
  return 1;
}

static inline int PQfireResultCreateEvents(PGconn *conn, PGresult *r) {
  if (!r) {
    return 0;
  }
  int ok = 1;
  for (pq_event *e = r->events; e; e = e->next) {
    if (!e->initialized) {
      PGEventResultCreate info = {conn, r};
      e->initialized = e->proc(PGEVT_RESULTCREATE, &info, e->pass) != 0;
      if (!e->initialized) {
        ok = 0;
      }
    }
  }
  return ok;
}

#endif
