-- T7.19 (ADR 0042): two studios make a film together. One leads it and owns it; its partner pays a part of the costs and gets a part of the income.

CREATE TABLE partner_talk(
  id INTEGER PRIMARY KEY,
  project_id INTEGER NOT NULL REFERENCES project(id),
  lead_id INTEGER NOT NULL REFERENCES company(id),       -- makes the film
  partner_id INTEGER NOT NULL REFERENCES company(id),
  opened_at INTEGER NOT NULL,
  mood_bp INTEGER NOT NULL CHECK(mood_bp BETWEEN 5000 AND 15000), -- private: how keen the other studio is
  status TEXT NOT NULL CHECK(status IN('open','signed','declined','withdrawn','expired')),
  awaiting TEXT CHECK(awaiting IN('lead','partner')),
  closed_at INTEGER,
  reason TEXT NOT NULL DEFAULT '',
  CHECK(lead_id<>partner_id),
  CHECK((status='open')=(closed_at IS NULL)),
  CHECK((status='open')=(awaiting IS NOT NULL))
);
CREATE UNIQUE INDEX partner_talk_one_open ON partner_talk(project_id) WHERE status='open';
CREATE INDEX partner_talk_by_project ON partner_talk(project_id,partner_id);
CREATE INDEX partner_talk_by_lead ON partner_talk(lead_id,opened_at);
CREATE INDEX partner_talk_by_partner ON partner_talk(partner_id,opened_at);

CREATE TABLE partner_offer(
  id INTEGER PRIMARY KEY,
  talk_id INTEGER NOT NULL REFERENCES partner_talk(id),
  revision INTEGER NOT NULL CHECK(revision>=1),
  from_side TEXT NOT NULL CHECK(from_side IN('lead','partner')),
  is_final INTEGER NOT NULL DEFAULT 0 CHECK(is_final IN(0,1)),
  cost_bp INTEGER NOT NULL CHECK(cost_bp BETWEEN 1 AND 9999),     -- the partner's part of the costs
  income_bp INTEGER NOT NULL CHECK(income_bp BETWEEN 1 AND 9999), -- and of the income
  created_at INTEGER NOT NULL,
  expires_at INTEGER NOT NULL CHECK(expires_at>=created_at),
  UNIQUE(talk_id,revision)
);
CREATE TRIGGER partner_offer_immutable BEFORE UPDATE ON partner_offer
BEGIN SELECT RAISE(ABORT,'partner offers are immutable; send a new revision'); END;
CREATE TRIGGER partner_offer_no_delete BEFORE DELETE ON partner_offer
BEGIN SELECT RAISE(ABORT,'partner offers are immutable; send a new revision'); END;

-- A signed deal. The terms never change; the sums are what the books of the film said when both studios last settled.
CREATE TABLE coproduction(
  id INTEGER PRIMARY KEY,
  talk_id INTEGER NOT NULL UNIQUE REFERENCES partner_talk(id),
  project_id INTEGER NOT NULL UNIQUE REFERENCES project(id),
  lead_id INTEGER NOT NULL REFERENCES company(id),
  partner_id INTEGER NOT NULL REFERENCES company(id),
  signed_at INTEGER NOT NULL,
  cost_bp INTEGER NOT NULL CHECK(cost_bp BETWEEN 1 AND 9999),
  income_bp INTEGER NOT NULL CHECK(income_bp BETWEEN 1 AND 9999),
  most_minor INTEGER NOT NULL CHECK(most_minor>0),       -- the partner never pays more, in the lead's money
  lead_currency TEXT NOT NULL REFERENCES currency(code),
  partner_currency TEXT NOT NULL REFERENCES currency(code),
  status TEXT NOT NULL CHECK(status IN('signed','running','ending','ended')), -- ending: only what is still owed is paid
  started_at INTEGER,                                    -- the green light: from here on money moves
  ends_at INTEGER,                                       -- known once the film has opened
  ended_at INTEGER,
  end_reason TEXT NOT NULL DEFAULT '' CHECK(end_reason IN('','cancelled','not_made','time','partner_closed','lead_closed')),
  entry_cursor INTEGER NOT NULL DEFAULT 0,               -- the last booking of the lead that was counted
  costs_minor INTEGER NOT NULL DEFAULT 0,                -- of the film, in the lead's money
  income_minor INTEGER NOT NULL DEFAULT 0,
  stars_minor INTEGER NOT NULL DEFAULT 0,                -- shares of directors and leads, taken off the income
  paid_minor INTEGER NOT NULL DEFAULT 0 CHECK(paid_minor>=0),         -- by the partner, in the lead's money
  paid_partner_minor INTEGER NOT NULL DEFAULT 0,                      -- the same in the partner's money, at the rates of the days
  received_minor INTEGER NOT NULL DEFAULT 0 CHECK(received_minor>=0), -- the partner's part of the income, in the lead's money
  received_partner_minor INTEGER NOT NULL DEFAULT 0,
  owed_to_lead_minor INTEGER NOT NULL DEFAULT 0,         -- what could not be paid yet, in the lead's money; below 0: to the partner
  owed_to_partner_minor INTEGER NOT NULL DEFAULT 0 CHECK(owed_to_partner_minor>=0),
  payments INTEGER NOT NULL DEFAULT 0,
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  CHECK(lead_id<>partner_id),
  CHECK((status='signed')<=(started_at IS NULL)),
  CHECK((status IN('running','ending'))<=(started_at IS NOT NULL)),
  CHECK((status='ended')=(ended_at IS NOT NULL)),
  CHECK((status='ended')<=(end_reason<>''))
);
CREATE INDEX coproduction_by_lead ON coproduction(lead_id,status);
CREATE INDEX coproduction_by_partner ON coproduction(partner_id,status);
CREATE INDEX coproduction_open ON coproduction(id) WHERE status<>'ended';
CREATE TRIGGER coproduction_fixed BEFORE UPDATE ON coproduction
WHEN NEW.talk_id<>OLD.talk_id OR NEW.project_id<>OLD.project_id OR NEW.lead_id<>OLD.lead_id OR NEW.partner_id<>OLD.partner_id OR NEW.signed_at<>OLD.signed_at OR
  NEW.cost_bp<>OLD.cost_bp OR NEW.income_bp<>OLD.income_bp OR NEW.most_minor<>OLD.most_minor OR NEW.lead_currency<>OLD.lead_currency OR NEW.partner_currency<>OLD.partner_currency OR
  OLD.status='ended'
BEGIN SELECT RAISE(ABORT,'signed co-productions are immutable'); END;
CREATE TRIGGER coproduction_no_delete BEFORE DELETE ON coproduction
BEGIN SELECT RAISE(ABORT,'co-productions are a permanent record'); END;
