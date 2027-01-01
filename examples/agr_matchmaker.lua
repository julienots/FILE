-- Attach to one active entity on each client. The game retains the session
-- after connection, so switching from a lobby to a game scene is safe.
local Match = {properties = {url="http://127.0.0.1:8085", queue="duel"}}

function Match:cancel(reason)
    self.finished = true
    if self.pending then agr.http.cancel(self.pending) end
    if self.ticket then agr.http.request{method="DELETE",url=self.ticket} end
    if self.opened then agr.net.leave() end
    if reason then agr.warn("AGR matchmaking", reason) end
end

function Match:receive(reply)
    if self.finished then return end
    self.pending = nil
    if not reply.ok then return self:cancel(reply.error or reply.status) end
    local data = agr.json.decode(reply.body)
    if not data or not data.ticket then return self:cancel("Invalid server response") end
    self.ticket = self.url .. "/tickets/" .. data.ticket
    if data.status == "host" then
        agr.net.setPassword(data.match)
        local ok, err = agr.net.host(0, 2)
        if not ok then return self:cancel(err) end
        self.opened = true
        self.pending = agr.http.post(self.ticket, {port=agr.net.port()}, self.receiveReply)
    elseif data.status == "join" then
        agr.net.setPassword(data.match)
        local ok, err = agr.net.join(data.address, data.port)
        if not ok then return self:cancel(err) end
        self.opened = true
    elseif data.status == "waiting" or data.status == "starting" then
        self.pollIn = 0.5
    elseif data.status ~= "ready" then
        self:cancel(data.status)
    end
end

function Match:onStart()
    if agr.net.role() ~= "none" then self.finished = true; return end
    self.receiveReply = function(r) self:receive(r) end
    self.timeout = 90
    self.pending = agr.http.post(self.url .. "/tickets", {queue=self.queue}, self.receiveReply)
end

function Match:onUpdate(dt)
    if self.finished then return end
    self.timeout = self.timeout - dt
    if self.opened and #agr.net.peers() > 0 then
        self.finished = true
        agr.log("AGR match connected", agr.net.role())
    elseif self.timeout <= 0 then
        self:cancel("Timeout")
    elseif self.pollIn then
        self.pollIn = self.pollIn - dt
        if self.pollIn <= 0 then
            self.pollIn = nil
            self.pending = agr.http.get(self.ticket, self.receiveReply)
        end
    end
end

function Match:onDestroy()
    if not self.finished then self:cancel() end
end

return Match
