"""Encrypted HTTPS integration test against a real server executable.

Usage: python tests/subscription_http.py /absolute/path/to/server
Requires Python cryptography. Uses only a temporary DB, keys and dataset.
"""
import base64
import hashlib
import http.client
import importlib.util
import json
import os
import pathlib
import socket
import sqlite3
import ssl
import subprocess
import sys
import tempfile
import time
import uuid
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import padding
from cryptography.hazmat.primitives.ciphers.aead import AESGCM

ROOT = pathlib.Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("subscriptions",ROOT/"tools/subscriptions.py")
billing = importlib.util.module_from_spec(spec)
spec.loader.exec_module(billing)


def b64(data):
    return base64.urlsafe_b64encode(data).rstrip(b"=").decode()


def unb64(data):
    return base64.urlsafe_b64decode(data + "=" * (-len(data) % 4))


def run(server_binary):
    checks = 0
    with tempfile.TemporaryDirectory(prefix="subscription-http-") as temp:
        root=pathlib.Path(temp);storage=root/"persistent-server-data";data=storage/"documents";data.mkdir(parents=True)
        for name,body in {"documents.json":{"items":[]},"dictionaries/dictionaries.json":{},
                          "manifest.json":{"files":[],"datasetVersion":hashlib.sha256(b"test").hexdigest()},
                          "version.json":{"datasetVersion":hashlib.sha256(b"test").hexdigest()}}.items():
            path=data/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(json.dumps(body))
        with socket.socket() as port_socket:
            port_socket.bind(("127.0.0.1",0));port=port_socket.getsockname()[1]
        env={k:v for k,v in os.environ.items() if not k.lower().endswith("_proxy")}
        for name in ("DOCUMENT_SERVER_DATA_ROOT","DOCUMENT_SERVER_KEYS_ROOT","DOCUMENT_SERVER_FORUM_DB_PATH","ANALYTICS_REPORT_DIR"):env.pop(name,None)
        env.update(DOCUMENT_SERVER_STORAGE_ROOT=str(storage),ANALYTICS_REPORT_ENABLED="0",DOCUMENT_SERVER_PORT=str(port),
                   DOCUMENT_SERVER_FORUM_SEED_DEMO="0",DOCUMENT_SERVER_REQUIRE_JWT="1",
                   DOCUMENT_SERVER_REQUIRE_PAYLOAD_ENCRYPTION="1",AUTH_ALLOW_REGISTRATION="1")
        with (root/"server.log").open("w+") as log:
            server=subprocess.Popen([str(pathlib.Path(server_binary).resolve())],env=env,cwd=root,stdout=log,stderr=log)
            try:
                deadline=time.monotonic()+30
                while time.monotonic()<deadline:
                    if server.poll() is not None:
                        log.seek(0);raise RuntimeError(log.read())
                    try:
                        with socket.create_connection(("localhost",port),.2):break
                    except OSError:time.sleep(.05)
                else:raise RuntimeError("Server did not start")
                cert=storage/"keys/cert.pem"
                context=ssl.create_default_context(cafile=str(cert))
                public=serialization.load_pem_public_key((storage/"keys/server_encryption_public.pem").read_bytes())
                db=storage/"forum/forum.sqlite"

                def request(method,path,body=None,token=None,expected=200):
                    nonlocal checks
                    key=os.urandom(32);request_id=uuid.uuid4().hex
                    encrypted=public.encrypt(key,padding.OAEP(mgf=padding.MGF1(hashes.SHA256()),algorithm=hashes.SHA256(),label=None))
                    headers={"X-Content-Encryption":"A256GCM","X-Encrypted-Key":b64(encrypted),
                             "X-Request-Id":request_id,"X-Encryption-AAD-Mode":"request-id-v1", "Connection":"close"}
                    if token:headers["Authorization"]="Bearer "+token
                    raw=json.dumps(body).encode() if body is not None else None
                    if raw is not None:headers["Content-Type"]="application/json"
                    conn=http.client.HTTPSConnection("localhost",port,context=context,timeout=10)
                    try:
                        conn.request(method,path,body=raw,headers=headers)
                        response=conn.getresponse();cipher=response.read()
                        assert response.getheader("X-Request-Id")==request_id
                        plaintext=AESGCM(key).decrypt(unb64(response.getheader("X-Encryption-IV")),
                            cipher+unb64(response.getheader("X-Encryption-Tag")),request_id.encode())
                        result=json.loads(plaintext)
                        assert response.status==expected,(method,path,response.status,result)
                        checks+=1
                        return result
                    finally:conn.close()

                password="subscription test password 2026"
                def register(email):
                    request("POST","/api/auth/v1/register",{"displayName":"Test user","email":email,"password":password},expected=201)
                    return request("POST","/api/auth/v1/login",{"email":email,"password":password})
                account=register("first@example.com");token=account["accessToken"];user=account["user"]["id"]
                second=register("second@example.com")
                assert not request("GET","/api/subscription/v1/me",token=token)["subscription"]["active"]
                request("GET","/api/subscription/v1/me",expected=401)
                request("POST","/api/subscription/v1/me",{"active":True,"userId":user},token,405)
                paid_paths=[("GET","/api/documents"),("GET","/api/client/manifest"),
                            ("GET","/api/client/files/documents.json"),("GET","/api/client/version"),
                            ("GET","/documents/documents.json"),("POST","/download?name=documents.json"),
                            ("GET","/api/forum/v1/home")]
                for method,path in paid_paths:
                    assert request(method,path,token=token,expected=403)["code"]=="subscription_required"
                request("GET","/api/forum/v1/me",token=token)
                request("GET","/api/support/v1/requests",token=token)
                # A user cannot choose another account through a query string.
                billing.grant_access(db,user,int(time.time())+3600,"test:payment:1")
                assert request("GET","/api/subscription/v1/me",token=token)["subscription"]["active"]
                assert not request("GET","/api/subscription/v1/me?userId="+user,token=second["accessToken"])["subscription"]["active"]
                for method,path in paid_paths:request(method,path,token=token)
                billing.revoke_access(db,user,"test:refund:1")
                for method,path in paid_paths:request(method,path,token=token,expected=403)
                # Refreshing does not grant access or require a subscription to log in.
                renewed=request("POST","/api/auth/v1/refresh",{"refreshToken":account["refreshToken"]})
                token=renewed["accessToken"]
                request("GET","/api/documents",token=token,expected=403)
                billing.grant_access(db,user,int(time.time())+3600,"test:payment:2",reactivate=True)
                request("GET","/api/documents",token=token)
                with sqlite3.connect(db) as sql:
                    sql.execute("UPDATE auth_subscriptions SET starts_at=0,expires_at=? WHERE user_id=?",(int(time.time()),user))
                assert request("GET","/api/subscription/v1/me",token=token)["subscription"]["status"]=="expired"
                request("GET","/api/documents",token=token,expected=403)
                with sqlite3.connect(db) as sql:
                    sql.execute("UPDATE auth_subscriptions SET starts_at=?,expires_at=? WHERE user_id=?",(int(time.time())+60,int(time.time())+3600,user))
                assert request("GET","/api/subscription/v1/me",token=token)["subscription"]["status"]=="scheduled"
                request("GET","/api/documents",token=token,expected=403)
                with sqlite3.connect(db) as sql:
                    sql.execute("UPDATE auth_subscriptions SET status='trialing',starts_at=0 WHERE user_id=?",(user,))
                request("GET","/api/documents",token=token)
                # Database errors fail closed, including for a previously valid JWT.
                with sqlite3.connect(db) as sql:sql.execute("ALTER TABLE auth_subscriptions RENAME TO temporarily_unavailable")
                request("GET","/api/documents",token=token,expected=503)
                request("GET","/api/subscription/v1/me",token=token,expected=503)
                with sqlite3.connect(db) as sql:sql.execute("ALTER TABLE temporarily_unavailable RENAME TO auth_subscriptions")
                # Correctly signed legacy service tokens no longer bypass account sessions.
                private=serialization.load_pem_private_key((storage/"keys/jwt_private.pem").read_bytes(),password=None)
                claims={"iss":"legacy-service","sub":user,"scope":"documents:read forum:*", "jti":uuid.uuid4().hex,
                        "iat":int(time.time()),"exp":int(time.time())+600}
                unsigned=b64(json.dumps({"alg":"RS256","typ":"JWT"}).encode())+"."+b64(json.dumps(claims).encode())
                legacy=unsigned+"."+b64(private.sign(unsigned.encode(),padding.PKCS1v15(),hashes.SHA256()))
                request("GET","/api/documents",token=legacy,expected=401)
                request("POST","/api/auth/v1/logout",{},token)
                request("GET","/api/documents",token=token,expected=401)
                request("GET","/api/subscription/v1/me",token=token,expected=401)
                print(f"PASS: {checks} encrypted HTTPS requests; active, trial, expired, scheduled, revoked, isolation, legacy routes, storage failure, refresh/logout")
            except Exception:
                log.flush();log.seek(0)
                print(log.read()[-5000:],file=sys.stderr)
                raise
            finally:
                server.terminate()
                try:server.wait(timeout=5)
                except subprocess.TimeoutExpired:server.kill();server.wait()


if __name__=="__main__":
    run(sys.argv[1])
