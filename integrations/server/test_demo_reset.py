from contextlib import closing
import json
import sqlite3
import time
import pytest
from app import create_app,provision
import voice_store as store
import openwa_bridge as bridge
from demo_reset import reset_device,sha256
from voice_audio import synthetic_wav

def test_confirmed_demo_reset_preserves_credentials_other_device_and_blocks_history(tmp_path,monkeypatch):
    path=tmp_path/"demo.sqlite3";create_app(path)
    device="kv-000000000001";other="kv-000000000002";phone="447700900123@c.us";now=time.time()
    for target,token in ((device,"a"*64),(other,"b"*64)):
        provision(path,target,token);store.provision_voice(path,target,token)
    first=store.commit_message(path,device,"000000000001-0000000000000001","OUT",synthetic_wav(.1),authorized_test=True)
    second=store.commit_message(path,other,"000000000002-0000000000000001","OUT",synthetic_wav(.1),authorized_test=True)
    config=tmp_path/"mvp.json";config.write_text(json.dumps(dict(device=device,contact=phone,enabled=True,authorized_test=True,enabled_at=now-100,extra_secret="preserved")))
    monkeypatch.setenv("KV_OPENWA_CONFIG",str(config))
    bridge.enqueue_uploaded(path,device,first["id"])
    with closing(store.connect(path)) as db,db:
        db.execute("INSERT INTO family_links(phone,device_id,authorized,authorized_test,consented_at) VALUES(?,?,1,1,?)",(phone[:-5],device,now))
        db.execute("INSERT INTO openwa_in(event_id,device_id,contact,payload,state,created_at) VALUES('test',?,?,?,'DONE',?)",(device,phone,"{}",now))
        db.execute("INSERT INTO wa_events(event_id,kind,device_id,state,created_at) VALUES('old','audio',?,'PENDING',?)",(device,now))
        db.execute("INSERT INTO wa_jobs(id,message_id,phone,state,created_at) VALUES('job',?,?,'PENDING',?)",(first["id"],phone[:-5],now))
        protected={t:[tuple(r) for r in db.execute("SELECT * FROM "+t+" ORDER BY 1")] for t in ("devices","voice_devices","family_links")}
    folder=tmp_path/"backup";folder.mkdir()
    with pytest.raises(PermissionError):reset_device(path,device,folder)
    assert not (folder/"server_before_demo_reset.sqlite3").exists()
    result=reset_device(path,device,folder,confirmed=True,config_path=config,epoch=now+1)
    assert result["status"]=="PASS" and all(n==0 for n in result["remaining"].values())
    assert result["protected_tables_unchanged"] and result["inbox_empty"]
    assert sha256(result["backup"])==result["backup_sha256"]
    with closing(sqlite3.connect(result["backup"])) as db:
        assert db.execute("SELECT count(*) FROM voice_messages").fetchone()[0]==2
    with closing(store.connect(path)) as db:
        assert protected=={t:[tuple(r) for r in db.execute("SELECT * FROM "+t+" ORDER BY 1")] for t in protected}
        assert db.execute("SELECT id FROM voice_messages").fetchone()[0]==second["id"]
    cfg=bridge.settings();assert cfg.enabled_at==now+1
    event=dict(id="test_old_reply",type="ptt",fromMe=False,self="in",isGroupMsg=False,t=now,
               chatId=phone,sender={"id":phone},chat={"id":phone,"isGroup":False})
    event["from"]=phone
    assert not bridge.receive(path,cfg,event,{phone})
    assert json.loads(config.read_text())["extra_secret"]=="preserved"
