import { print } from "ziran";
import * as pq from "ziran/libpq/libpq";

export function main() {
  if (pq.pg_char_to_encoding("uTf-8") !== 6 || pq.pg_char_to_encoding("bogus") !== -1 ||
      pq.pg_encoding_to_char(35) !== "SJIS" || pq.pg_encoding_to_char(42) !== "" ||
      pq.pg_valid_server_encoding("windows-932") !== -1 || pq.pg_valid_server_encoding("unicode") !== 6 ||
      pq.pg_valid_server_encoding_id(34) !== 1 || pq.pg_valid_server_encoding_id(35) !== 0 ||
      pq.pg_encoding_to_char(6.5) !== null || pq.pg_valid_server_encoding_id(2147483648) !== null) {
    throw new Error("encoding lookup");
  }
  if (pq.PQdsplen("界", 6) !== 2 || pq.PQdsplen("\u0301", 6) !== 0 ||
      pq.PQdsplen("\t", 6) !== -1 || pq.PQdsplen("", 6) !== 0 || pq.PQdsplen("x", 0.5) !== null ||
      pq.PQmblen("界", 6) !== 3 || pq.PQmblenBounded("", 6) !== 0) {
    throw new Error("character widths");
  }
  if (pq.PQescapeString("é'\\") !== "é''\\\\" || pq.PQescapeString("") !== "") {
    throw new Error("string escaping");
  }
  const env = pq.PQenv2encoding();
  if (env < 0 || env > 41) throw new Error("client environment");
  print("libpq managed encoding PASS");
}
